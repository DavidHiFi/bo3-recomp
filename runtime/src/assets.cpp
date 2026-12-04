#include "assets.h"

#include <SDL3/SDL.h>

#include <cstring>

#ifdef BO3_PACK_FILE
// the shader base pack of this game, linked into the executable (CMakeLists.txt)
#ifdef _WIN32
#define BO3_PACK_SECTION ".section .rdata,\"dr\"\n"
#else
#define BO3_PACK_SECTION ".section .rodata\n"
#endif
__asm__(BO3_PACK_SECTION ".global bo3_pack_start\nbo3_pack_start:\n.incbin \"" BO3_PACK_FILE "\"\n.global bo3_pack_end\nbo3_pack_end:\n.text\n");
extern "C" const uint8_t bo3_pack_start[], bo3_pack_end[];
#endif

bool HostLoadAsset(const char* name, std::vector<uint8_t>& out)
{
#ifdef BO3_PACK_FILE
    if (strstr(name, "shaderbase_") && strstr(name, ".pack") && bo3_pack_end > bo3_pack_start)
    {
        out.assign(bo3_pack_start, bo3_pack_end);
        return true;
    }
#endif
    size_t size = 0;
    void* data = SDL_LoadFile(name, &size);   // (the working folder; on Android the APK's assets)
    if (!data)
    {
        if (const char* base = SDL_GetBasePath()) data = SDL_LoadFile((std::string(base) + name).c_str(), &size);   // (next to the executable / in the bundle)
    }
    if (!data) return false;
    out.assign(static_cast<uint8_t*>(data), static_cast<uint8_t*>(data) + size);
    SDL_free(data);
    return true;
}
