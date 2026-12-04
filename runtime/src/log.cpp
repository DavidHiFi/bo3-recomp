#include "log.h"
#include "thread.h"

#include <chrono>
#ifdef __ANDROID__
#include <android/log.h>
#include <cstdio>
#include <cstdlib>
#include <unistd.h>
#endif
#include <mutex>
#include <string>
#if defined(_WIN32) || defined(BO3_IOS)
#include <SDL3/SDL.h>
#endif

bool g_logImports = false;

void LogImpl(const char* level, const char* fmt, ...)
{
    static std::mutex m;
    static auto t0 = std::chrono::steady_clock::now();
    char buf[2048];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    GuestThread* th = CurrentThread();
    std::lock_guard lock(m);
    fprintf(stderr, "[%9.4f %s t%-2u] %s\n", t, level, th ? th->id : 0, buf);
#ifdef __ANDROID__
    // stderr goes nowhere on Android: logcat (tag BO3) and bo3.log in the data folder
    __android_log_print(level[0] == 'E' || level[0] == 'F' ? ANDROID_LOG_ERROR : level[0] == 'W' ? ANDROID_LOG_WARN : ANDROID_LOG_INFO, "BO3", "%s", buf);
    static FILE* f = fopen("bo3.log", "w");
    if (f) { fprintf(f, "[%9.4f %s t%-2u] %s\n", t, level, th ? th->id : 0, buf); fflush(f); }
    // the copy a tester can reach (Descargas/BO3Recomp, fd from com.bo3recomp.LogExport)
    // (set by Java after the library loaded: looked up until it is there)
    // (or the file log_fd in the data folder: translated arm64 libraries on x86 do not share Java's environment)
    static FILE* pub = nullptr;
    static int fileTries = 0;
    if (!pub)
    {
        int fd = -1;
        if (const char* e = getenv("BO3_LOG_FD")) fd = atoi(e);
        else if (fileTries < 20)
        {
            fileTries++;
            if (FILE* lf = fopen("log_fd", "r")) { if (fscanf(lf, "%d", &fd) != 1) fd = -1; fclose(lf); unlink("log_fd"); }
        }
        if (fd >= 0) pub = fdopen(fd, "w");
    }
    if (pub) { fprintf(pub, "[%9.4f %s t%-2u] %s\n", t, level, th ? th->id : 0, buf); fflush(pub); }
#elif !defined(_WIN32) && !defined(BO3_IOS)
    // Linux: also bo3.log next to the game (stderr is lost when the game is started from a launcher / the desktop)
    static FILE* lf = fopen("bo3.log", "w");
    if (lf) { fprintf(lf, "[%9.4f %s t%-2u] %s\n", t, level, th ? th->id : 0, buf); fflush(lf); }
#elif defined(_WIN32) || defined(BO3_IOS)
    // (iOS: bo3.log in the app's Documents, shown in the Files app)
    // next to the program (the working directory): bo3.log, flushed per line so a crash keeps it
    static FILE* f = fopen("bo3.log", "w");
    if (f) { fprintf(f, "[%9.4f %s t%-2u] %s\n", t, level, th ? th->id : 0, buf); fflush(f); }
    // a fatal error would otherwise just vanish (fullscreen window, then nothing)
    if (level[0] == 'F') SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "BO3 Recomp", (std::string(buf) + "\n\nMás detalles en bo3.log (junto al .exe).").c_str(), nullptr);
#endif
}

#include <unistd.h>
#ifdef BO3_PGO_GEN
extern "C" int __llvm_profile_write_file(void);   // (clang's profile runtime: the instrumented build writes its counters here)
#endif
void QuickExit(int code)
{
    fflush(stdout);
    fflush(stderr);
#ifdef BO3_PGO_GEN
    __llvm_profile_write_file();   // (_exit skips the runtime's atexit hook)
#endif
    _exit(code);
}
