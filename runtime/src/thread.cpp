#include "thread.h"
#include "arch.h"
#include "guest.h"
#include "loader.h"

#include <pthread.h>
#ifdef __APPLE__
#include <mach/mach.h>
#include <pthread/qos.h>
#endif
#include <csignal>
#include <cstring>
#include <string>
#include <algorithm>
#include <chrono>
#include <ctime>

#ifdef _WIN32
extern "C" __declspec(dllimport) void* GetCurrentProcess();
extern "C" __declspec(dllimport) void* GetCurrentThread();
extern "C" __declspec(dllimport) int DuplicateHandle(void*, void*, void*, void**, unsigned long, int, unsigned long);
static void ThreadRememberOsHandle(GuestThread& t)   // (GetThreadTimes needs a real handle: the calling thread's, duplicated)
{
    void* h = nullptr;
    if (DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &h, 0x0040 /* THREAD_QUERY_INFORMATION */, 0, 0)) t.osHandle = h;
}
#else
static void ThreadRememberOsHandle(GuestThread&) {}
#endif

namespace
{
thread_local GuestThread* t_thread = nullptr;
thread_local std::shared_ptr<GuestThread> t_threadRef;
std::atomic<uint32_t> s_nextId{ 1 };
std::atomic<uint32_t> s_live{ 0 };
std::mutex s_threadsLock;
std::vector<std::shared_ptr<GuestThread>> s_threads;   // keeps running threads alive

struct ThreadExit { uint32_t code; };
}

GuestThread::~GuestThread()
{
    delete ctx;
    if (host.joinable()) host.detach();
}

GuestThread* CurrentThread() { return t_thread; }
std::shared_ptr<KObject> CurrentThreadObject() { return t_threadRef; }
PPCContext& CurrentContext() { return *t_thread->ctx; }
uint32_t ThreadCount() { return s_live; }

void GuestCall(PPCContext& ctx, uint32_t addr)
{
    PPCFunc* f = GuestLookup(addr);
    if (!f) Fatal("call to unknown guest function 0x%08X (lr=0x%08llX)", addr, (unsigned long long)ctx.lr);
    f(ctx, g_base);
}

[[noreturn]] void ThreadExitCurrent(uint32_t exitCode) { throw ThreadExit{ exitCode }; }

static void ThreadEntry(std::shared_ptr<GuestThread> t)
{
    t_thread = t.get();
    t_threadRef = t;
    // Alternate signal stack so the crash handler works even if the host stack overflows.
#ifndef _WIN32
    static thread_local std::vector<uint8_t> altStack(256 * 1024);
    stack_t ss{};
    ss.ss_sp = altStack.data();
    ss.ss_size = altStack.size();
    sigaltstack(&ss, nullptr);
#endif
    char name[16];
    snprintf(name, sizeof(name), "guest-%u", t->id);
    pthread_setname_np(pthread_self(), name);
    t->pthread = pthread_self();
    ThreadRememberOsHandle(*t);

    // Wait while suspended.
    {
        std::unique_lock lock(g_dispatchLock);
        g_dispatchCv.wait(lock, [&] { return t->suspendCount <= 0; });
    }

    PPCContext& ctx = *t->ctx;
    ctx.fpscr.loadFromHost();
    ctx.fpscr.storeFromGuest(PPC_ROUND_NEAREST);
    ctx.fpscr.disableFlushModeUnconditional();

    uint32_t code = 0;
    try
    {
        if (t->xapiStartup)
        {
            ctx.r3.u64 = t->startAddress;
            ctx.r4.u64 = t->startContext;
            GuestCall(ctx, t->xapiStartup);
        }
        else
        {
            ctx.r3.u64 = t->startContext;
            GuestCall(ctx, t->startAddress);
        }
        code = ctx.r3.u32;
    }
    catch (const ThreadExit& e)
    {
        code = e.code;
    }
    Log("thread %u exited (code 0x%X)", t->id, code);
    {
        std::lock_guard lock(g_dispatchLock);
        t->exitCode = code;
        t->terminated = true;
        GuestWrite32(t->guestBody + 4, 1);
    }
    DispatchNotify();
    s_live--;
    std::lock_guard lock(s_threadsLock);
    std::erase(s_threads, t);
}

static bool SetupGuestThread(GuestThread* tp, uint32_t stackSize);

std::shared_ptr<GuestThread> ThreadCreate(uint32_t stackSize, uint32_t xapiStartup, uint32_t startAddress,
                                          uint32_t startContext, bool suspended, bool isMain)
{
    auto t = std::make_shared<GuestThread>();
    t->id = s_nextId++;
    t->xapiStartup = xapiStartup;
    t->startAddress = startAddress;
    t->startContext = startContext;
    t->suspendCount = suspended ? 1 : 0;
    if (!SetupGuestThread(t.get(), stackSize)) return nullptr;

    {
        std::lock_guard lock(s_threadsLock);
        s_threads.push_back(t);
    }
    s_live++;
    Log("thread %u created: entry 0x%08X ctx 0x%08X xapi 0x%08X stack 0x%08X+0x%X%s%s", t->id, startAddress,
        startContext, xapiStartup, t->stackBase, t->stackSize, suspended ? " (suspended)" : "", isMain ? " [main]" : "");
    t->host = std::thread(ThreadEntry, t);
    t->host.detach();
    return t;
}

static bool SetupGuestThread(GuestThread* tp, uint32_t stackSize)
{
    GuestThread* t = tp;
    t->tlsSlots.assign(1024, 0);

    if (stackSize == 0) stackSize = g_module.stackSize;
    stackSize = std::max<uint32_t>((stackSize + 0xFFF) & ~0xFFFu, 0x10000);
    t->stackSize = stackSize;
    t->stackBase = g_virtualHeap.Alloc(stackSize, 0x10000);
    if (!t->stackBase) return false;

    // KTHREAD (also the thread's dispatcher object)
    ObjectCreateGuestBody(t, DISP_THREAD, 0x200);
    t->kthread = t->guestBody;

    // Static TLS: copy of the module's TLS template.
    uint32_t tlsSize = std::max<uint32_t>(g_module.tlsDataSize, 4);
    t->tlsStatic = GuestAlloc(tlsSize);
    if (g_module.tlsRawSize && g_module.tlsRawAddress)
        memcpy(g_base + t->tlsStatic, g_base + g_module.tlsRawAddress, g_module.tlsRawSize);

    t->pcr = GuestAlloc(0x1000);
    uint32_t top = t->stackBase + stackSize;
    GuestWrite32(t->pcr + 0x00, t->tlsStatic);
    GuestWrite32(t->pcr + 0x30, t->pcr);
    GuestWrite32(t->pcr + 0x70, top);
    GuestWrite32(t->pcr + 0x74, t->stackBase);
    GuestWrite32(t->pcr + 0x100, t->kthread);
    GuestWrite8(t->pcr + 0x10C, uint8_t(t->id % 6));

    GuestWrite32(t->kthread + 0x5C, top);
    GuestWrite32(t->kthread + 0x60, t->stackBase);
    GuestWrite32(t->kthread + 0x68, t->tlsStatic);
    GuestWrite32(t->kthread + 0x14C, t->id);

    t->ctx = new PPCContext{};
    t->ctx->r1.u64 = top - 0x100;   // leave room for the back chain / red zone
    t->ctx->r13.u64 = t->pcr;
    return true;
}

std::shared_ptr<GuestThread> ThreadCreateHost(const char* name, std::function<void(GuestThread&)> body)
{
    auto t = std::make_shared<GuestThread>();
    t->id = s_nextId++;
    if (!SetupGuestThread(t.get(), 0x40000)) Fatal("cannot create host thread %s", name);
    {
        std::lock_guard lock(s_threadsLock);
        s_threads.push_back(t);
    }
    std::string n = name;
    t->host = std::thread([t, body, n] {
        t_thread = t.get();
        t_threadRef = t;
#ifndef _WIN32
        static thread_local std::vector<uint8_t> altStack(256 * 1024);
        stack_t ss{};
        ss.ss_sp = altStack.data();
        ss.ss_size = altStack.size();
        sigaltstack(&ss, nullptr);
#endif
        pthread_setname_np(pthread_self(), n.substr(0, 15).c_str());
        ThreadPlace(n.c_str());
        t->pthread = pthread_self();
        ThreadRememberOsHandle(*t);
        t->ctx->fpscr.loadFromHost();
        body(*t);
    });
    t->host.detach();
    Log("host thread %u (%s) created", t->id, name);
    return t;
}

void GuestCallOnThread(GuestThread& t, uint32_t addr, uint32_t r3, uint32_t r4, uint32_t r5, uint32_t r6)
{
    PPCContext& ctx = *t.ctx;
    ctx.r1.u64 = t.stackBase + t.stackSize - 0x100;
    ctx.r13.u64 = t.pcr;
    ctx.r3.u64 = r3;
    ctx.r4.u64 = r4;
    ctx.r5.u64 = r5;
    ctx.r6.u64 = r6;
    GuestCall(ctx, addr);
}

void ThreadResume(GuestThread* t)
{
    {
        std::lock_guard lock(g_dispatchLock);
        if (t->suspendCount > 0) t->suspendCount--;
    }
    DispatchNotify();
}

void ThreadSuspend(GuestThread* t)
{
    std::lock_guard lock(g_dispatchLock);
    t->suspendCount++;
    // NOTE: only takes effect for threads that haven't started yet; suspending a running
    // host thread at an arbitrary point isn't supported.
}

int RunMainThread(uint32_t entry)
{
    auto t = ThreadCreate(g_module.stackSize, 0, entry, 0, false, true);
    if (!t) Fatal("cannot create main thread");
    std::unique_lock lock(g_dispatchLock);
    g_dispatchCv.wait(lock, [&] { return t->terminated; });
    return int(t->exitCode);
}

// ---- CPU use per guest thread (the log's "threads:" line): where the cores go on a slow machine
#ifdef _WIN32
extern "C" __declspec(dllimport) int GetThreadTimes(void*, void*, void*, void*, void*);
extern "C" __declspec(dllimport) int GetProcessTimes(void*, void*, void*, void*, void*);
extern "C" __declspec(dllimport) void* GetCurrentProcess();
static uint64_t FtNs(const uint64_t* a) { return *a * 100; }
static uint64_t ThreadCpuNs(GuestThread& t)
{
    uint64_t c, e, k, u;
    if (!t.osHandle || !GetThreadTimes(t.osHandle, &c, &e, &k, &u)) return 0;
    return FtNs(&k) + FtNs(&u);
}
static uint64_t ProcessCpuNs()
{
    uint64_t c, e, k, u;
    return GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u) ? FtNs(&k) + FtNs(&u) : 0;
}
#else
static uint64_t ThreadCpuNs(GuestThread& t)
{
#ifdef __APPLE__
    // (no per-thread CPU clock by pthread id on Apple platforms: the Mach thread's basic info has its user + system time)
    if (!t.pthread) return 0;
    thread_basic_info_data_t info;
    mach_msg_type_number_t cnt = THREAD_BASIC_INFO_COUNT;
    if (thread_info(pthread_mach_thread_np(t.pthread), THREAD_BASIC_INFO, reinterpret_cast<thread_info_t>(&info), &cnt) != KERN_SUCCESS) return 0;
    return (uint64_t(info.user_time.seconds) + uint64_t(info.system_time.seconds)) * 1000000000ull +
           (uint64_t(info.user_time.microseconds) + uint64_t(info.system_time.microseconds)) * 1000ull;
#else
    clockid_t cid;
    timespec ts;
    if (!t.pthread || pthread_getcpuclockid(t.pthread, &cid) != 0 || clock_gettime(cid, &ts) != 0) return 0;
    return uint64_t(ts.tv_sec) * 1000000000ull + uint64_t(ts.tv_nsec);
#endif
}
static uint64_t ProcessCpuNs()
{
    timespec ts;
    return clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts) == 0 ? uint64_t(ts.tv_sec) * 1000000000ull + uint64_t(ts.tv_nsec) : 0;
}
#endif

void ThreadCpuReport()
{
    static auto lastT = std::chrono::steady_clock::now();
    static uint64_t lastProc = ProcessCpuNs();
    const auto now = std::chrono::steady_clock::now();
    const double wall = std::chrono::duration<double>(now - lastT).count();
    if (wall < 4.0) return;
    const uint64_t proc = ProcessCpuNs();
    std::vector<std::pair<double, std::string>> rows;
    {
        std::lock_guard lock(s_threadsLock);
        for (auto& t : s_threads)
        {
            const uint64_t ns = ThreadCpuNs(*t);
            const double pct = ns > t->cpuPrevNs ? double(ns - t->cpuPrevNs) / (wall * 1e9) * 100.0 : 0.0;
            t->cpuPrevNs = ns;
            if (pct >= 3.0) rows.emplace_back(pct, (t->name.empty() ? "t" + std::to_string(t->id) : t->name));
        }
    }
    std::sort(rows.begin(), rows.end(), [](auto& a, auto& b) { return a.first > b.first; });
    std::string line;
    char b[96];
    for (size_t i = 0; i < rows.size() && i < 9; i++) { snprintf(b, sizeof(b), " %s %.0f%%,", rows[i].second.c_str(), rows[i].first); line += b; }
    Log("threads: process %.0f%% of one core (%u cores);%s", double(proc - lastProc) / (wall * 1e9) * 100.0, std::thread::hardware_concurrency(), line.c_str());
    lastProc = proc;
    lastT = now;
}

#ifdef _WIN32
void ThreadSampleAll(const char*) {}   // (no signals: the stall sampler is Linux / Android only)
#else
static void OnSampleSignal(int, siginfo_t*, void* uc)
{
    if (GuestThread* t = CurrentThread()) t->sampledRip = HostPc(uc);
}

void ThreadSampleAll(const char* why)
{
    static bool installed = [] {
        struct sigaction sa{};
        sa.sa_sigaction = OnSampleSignal;
        sa.sa_flags = SA_SIGINFO | SA_RESTART;
        sigaction(SIGUSR2, &sa, nullptr);
        return true;
    }();
    (void)installed;
    std::vector<std::shared_ptr<GuestThread>> ts;
    {
        std::lock_guard lock(s_threadsLock);
        ts = s_threads;
    }
    for (auto& t : ts) { t->sampledRip = 0; if (t->pthread) pthread_kill(t->pthread, SIGUSR2); }
    std::this_thread::sleep_for(std::chrono::milliseconds(3));
    for (auto& t : ts)
    {
        std::string extra;
        if (uint32_t cs = t->waitingCs.load())
        {
            uint32_t owner = GuestRead32(cs + 0x18);
            uint32_t ownerId = 0;
            for (auto& o : ts) if (o->kthread == owner) ownerId = o->id;
            char b[96];
            snprintf(b, sizeof(b), " [entering CS 0x%08X owned by t%u]", cs, ownerId);
            extra = b;
        }
        if (const void* o = t->waitingObj.load())
        {
            auto* ko = static_cast<const KObject*>(o);
            char b[96];
            snprintf(b, sizeof(b), " [waiting for %s %p body 0x%08X]", ko->type == KType::Event ? "event" : ko->type == KType::Semaphore ? "semaphore" : ko->type == KType::Thread ? "thread" : "object", o, ko->guestBody);
            extra += b;
        }
        Log("stall (%s): t%u rip 0x%llx%s guest %s", why, t->id, (unsigned long long)t->sampledRip.load(), extra.c_str(), t->ctx ? GuestBacktrace(*t->ctx, 10).c_str() : "-");
    }
}

#endif   // !_WIN32 (ThreadSampleAll)

#ifdef __linux__
#include <sched.h>
#endif
#ifdef _WIN32
extern "C" __declspec(dllimport) void* GetCurrentThread();
extern "C" __declspec(dllimport) int SetThreadPriority(void*, int);
#endif
void ThreadPlace(const char* name)
{
#ifdef _WIN32
    // The video decoder's worker threads (Bink "BinkAsy*", "Bink IO") decode a frame in slices: on a 2-core PC they got almost no time next to the
    // game's own busy threads and the last slices of every frame arrived late (the lower quarter of a new video showed the previous one, green rows
    // in the upper half). Above normal priority.
    if (name && !strncmp(name, "Bink", 4)) SetThreadPriority(GetCurrentThread(), 1);
#endif
#ifdef __linux__
    // Android default (measured on a 2 big + 6 little phone in Zombies: +5-7% fps): the game's main,
    // render and GPU-recording threads on the fast cores, the rest away from them. BO3_BIG_THREADS=off
    // turns it off.
#ifdef __ANDROID__
    static const char* kBig = "Main,2_Backend,gpu-cp";
    static const char* kLittle = "JQ Worker,gpu-pm4,Stream,Database,Netchan,3_Server";
#else
    static const char* kBig = nullptr;
    static const char* kLittle = nullptr;
#endif
#ifndef __linux__
    static const char* kBig = nullptr;
    static const char* kLittle = nullptr;
#endif
    static const bool off = getenv("BO3_BIG_THREADS") && strcmp(getenv("BO3_BIG_THREADS"), "off") == 0;
    static const char* big = off ? nullptr : getenv("BO3_BIG_THREADS") ? getenv("BO3_BIG_THREADS") : kBig;
    static const char* little = off ? nullptr : getenv("BO3_LITTLE_THREADS") ? getenv("BO3_LITTLE_THREADS") : kLittle;
    if ((!big && !little) || !name) return;
    auto listed = [&](const char* list) {
        if (!list) return false;
        std::string l = list;
        for (size_t p = 0; p <= l.size();)
        {
            size_t c = l.find(',', p);
            std::string item = l.substr(p, c == std::string::npos ? std::string::npos : c - p);
            if (!item.empty() && strncmp(name, item.c_str(), item.size()) == 0) return true;
            if (c == std::string::npos) break;
            p = c + 1;
        }
        return false;
    };
    bool toBig = listed(big), toLittle = !toBig && listed(little);
    if (!toBig && !toLittle) return;
    // big cores: those with the highest maximum frequency
    static cpu_set_t bigSet, littleSet;
    static bool init = [] {
        CPU_ZERO(&bigSet); CPU_ZERO(&littleSet);
        long top = 0, f[64] = {};
        int n = 0;
        for (; n < 64; n++)
        {
            char p[96];
            snprintf(p, sizeof(p), "/sys/devices/system/cpu/cpu%d/cpufreq/cpuinfo_max_freq", n);
            FILE* fp = fopen(p, "r");
            if (!fp) break;
            if (fscanf(fp, "%ld", &f[n]) != 1) f[n] = 0;
            fclose(fp);
            top = std::max(top, f[n]);
        }
        // fast cores: the top frequency tier, plus the next tiers until there are at least two (phones
        // with one "prime" core); nothing at all when every core is the same
        long cut = top;
        auto count = [&](long c) { int k = 0; for (int i = 0; i < n; i++) k += f[i] >= c; return k; };
        while (count(cut) < 2)
        {
            long next = 0;
            for (int i = 0; i < n; i++) if (f[i] < cut) next = std::max(next, f[i]);
            if (next == 0) break;
            cut = next;
        }
        for (int i = 0; i < n; i++) CPU_SET(i, f[i] >= cut ? &bigSet : &littleSet);
        if (CPU_COUNT(&littleSet) == 0) CPU_ZERO(&bigSet);
        return true;
    }();
    (void)init;
    cpu_set_t& set = toBig ? bigSet : littleSet;
    if (CPU_COUNT(&set) == 0) return;
    if (sched_setaffinity(0, sizeof(set), &set) == 0) Log("thread \"%s\" kept on the %s cores", name, toBig ? "big" : "little");
#elif defined(__APPLE__)
    // iOS (A16: 2 performance + 4 efficiency cores): the game's main, render and command-recording threads (the same names Android keeps on the big
    // cores) ask for the highest QoS class, which the scheduler runs on the performance cores. The worker threads keep the default class
    // (BO3_LITTLE_THREADS=<names> would give some of them the utility class, for experiments). BO3_BIG_THREADS=off turns it off.
    static const bool off = getenv("BO3_BIG_THREADS") && strcmp(getenv("BO3_BIG_THREADS"), "off") == 0;
    static const char* big = getenv("BO3_BIG_THREADS") ? getenv("BO3_BIG_THREADS") : "Main,2_Backend,gpu-cp";
    static const char* little = getenv("BO3_LITTLE_THREADS");
    if (off || !name) return;
    auto listed = [&](const char* list) {
        if (!list) return false;
        std::string l = list;
        for (size_t p = 0; p <= l.size();)
        {
            size_t c = l.find(',', p);
            std::string item = l.substr(p, c == std::string::npos ? std::string::npos : c - p);
            if (!item.empty() && strncmp(name, item.c_str(), item.size()) == 0) return true;
            if (c == std::string::npos) break;
            p = c + 1;
        }
        return false;
    };
    if (listed(big)) { pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0); Log("thread \"%s\": user-interactive QoS (performance cores)", name); }
    else if (listed(little)) { pthread_set_qos_class_self_np(QOS_CLASS_UTILITY, 0); Log("thread \"%s\": utility QoS (efficiency cores)", name); }
#else
    (void)name;
#endif
}
