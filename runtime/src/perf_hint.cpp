// Android performance hint (ADPF, API 33): tells the system how long the frames take against the frame time wanted, so its CPU / GPU
// governors raise the clocks sooner instead of ramping up after the frame rate already dropped. Loaded at run time (the app targets
// API 29+); on anything else it does nothing.
#include "log.h"
#ifdef __ANDROID__
#include <dlfcn.h>
#include <unistd.h>
#include <sys/syscall.h>
#include <cstdint>
#include <cstdlib>

namespace
{
using GetManager = void* (*)();
using CreateSession = void* (*)(void*, const int32_t*, size_t, int64_t);
using Report = int (*)(void*, int64_t);
using Update = int (*)(void*, int64_t);
GetManager pGetManager; CreateSession pCreate; Report pReport; Update pUpdate;
void* s_session = nullptr;
bool s_tried = false;
int64_t s_target = 0;
}

void PerfHintFrame(double workMs, int fpsLimit)
{
    if (!s_tried)
    {
        s_tried = true;
        if (getenv("BO3_NO_PERF_HINT")) return;
        void* lib = dlopen("libandroid.so", RTLD_NOW);
        if (!lib) return;
        pGetManager = reinterpret_cast<GetManager>(dlsym(lib, "APerformanceHint_getManager"));
        pCreate = reinterpret_cast<CreateSession>(dlsym(lib, "APerformanceHint_createSession"));
        pReport = reinterpret_cast<Report>(dlsym(lib, "APerformanceHint_reportActualWorkDuration"));
        pUpdate = reinterpret_cast<Update>(dlsym(lib, "APerformanceHint_updateTargetWorkDuration"));
        if (!pGetManager || !pCreate || !pReport) { Log("perf hint: not available on this Android"); return; }
        void* mgr = pGetManager();
        if (!mgr) return;
        int32_t tid = int32_t(syscall(SYS_gettid));
        s_target = int64_t(1e9 / (fpsLimit > 0 ? fpsLimit : 60));
        s_session = pCreate(mgr, &tid, 1, s_target);
        Log("perf hint: session %s (target %.1f ms)", s_session ? "created" : "refused", s_target / 1e6);
    }
    if (!s_session) return;
    int64_t want = int64_t(1e9 / (fpsLimit > 0 ? fpsLimit : 60));
    if (want != s_target && pUpdate) { s_target = want; pUpdate(s_session, want); }
    pReport(s_session, int64_t(workMs * 1e6));
}
#else
void PerfHintFrame(double, int) {}
#endif
