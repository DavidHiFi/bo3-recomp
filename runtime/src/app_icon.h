#pragma once
struct SDL_Window;
// BO3 logo as the window / taskbar icon (Linux, Windows, macOS; Android and iOS use the app icon)
void SetAppIcon(SDL_Window* w);
