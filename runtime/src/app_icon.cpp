#include "app_icon.h"
#include <SDL3/SDL.h>
#include "app_icon_data.h"

void SetAppIcon(SDL_Window* w)
{
#if !defined(__ANDROID__) && !defined(BO3_IOS)
    if (!w) return;
    SDL_Surface* s = SDL_CreateSurfaceFrom(64, 64, SDL_PIXELFORMAT_RGBA32, const_cast<unsigned char*>(kAppIcon64), 64 * 4);
    if (!s) return;
    SDL_SetWindowIcon(w, s);
    SDL_DestroySurface(s);
#else
    (void)w;
#endif
}
