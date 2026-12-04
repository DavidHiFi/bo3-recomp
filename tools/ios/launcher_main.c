// The executable of the iOS app. The two games (Zombies, Multiplayer) are frameworks in Frameworks/: this loads the one
// named in Documents/mode.txt ("zm" by default, "mp") and runs its main() (the game's own: it starts SDL's UIApplicationMain).
// The launcher screen inside the game changes mode.txt; the app has to be opened again for it to take effect.
#include <dlfcn.h>
#include <mach-o/dyld.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef int (*MainFn)(int, char**);

static void Fail(const char* home, const char* what, const char* detail)
{
    char path[1100];
    snprintf(path, sizeof(path), "%s/Documents/bo3_launch_error.txt", home);
    FILE* f = fopen(path, "w");
    if (f) { fprintf(f, "%s: %s\n", what, detail ? detail : "?"); fclose(f); }
    fprintf(stderr, "%s: %s\n", what, detail ? detail : "?");
}

int main(int argc, char** argv)
{
    const char* home = getenv("HOME");
    if (!home) home = ".";
    char exe[1024] = {0};
    uint32_t sz = sizeof(exe);
    if (_NSGetExecutablePath(exe, &sz) != 0) { Fail(home, "cannot find the app folder", NULL); return 1; }
    char* slash = strrchr(exe, '/');
    if (slash) *slash = 0;

    char kind[3] = "zm";
    char path[1100];
    snprintf(path, sizeof(path), "%s/Documents/mode.txt", home);
    FILE* mf = fopen(path, "r");
    if (mf)
    {
        char b[8] = {0};
        if (fgets(b, sizeof(b), mf) && b[0] == 'm' && b[1] == 'p') strcpy(kind, "mp");
        fclose(mf);
    }
    for (int attempt = 0; attempt < 2; attempt++)
    {
        snprintf(path, sizeof(path), "%s/Frameworks/bo3_%s.framework/bo3_%s", exe, kind, kind);
        void* h = dlopen(path, RTLD_NOW | RTLD_LOCAL);
        if (h)
        {
            MainFn m = (MainFn)dlsym(h, "main");
            if (m) return m(argc, argv);
            Fail(home, "no main in", path);
            return 1;
        }
        Fail(home, "dlopen failed", dlerror());
        if (!strcmp(kind, "zm")) break;
        strcpy(kind, "zm");   // (mp requested but not in this build: Zombies)
    }
    return 1;
}
