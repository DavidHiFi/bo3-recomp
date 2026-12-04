#pragma once
#include <cstdint>
#include <string>
struct SDL_Window;

// Loads bo3recomp.ini and applies the saved resolution / fullscreen setting.
void VideoOptionsInit(SDL_Window* w);
// F1: options dialog (resolution, fullscreen on/off). Main thread.
void VideoOptionsDialog(SDL_Window* w);
bool VideoOptionsFullscreen();
void VideoOptionsSetFullscreen(SDL_Window* w, bool on);
void VideoOptionsCycleOverlay();   // F2: performance overlay off / FPS / detailed
// Field of view override (0 = the game's own); read by the Dvar_GetInt hooks (mp/zm hooks.cpp).
int VideoOptionsFov();

// The boot logo movie (Cinematic_Play "Global_Logo") is skipped when skip_intro=1 in bo3recomp.ini (the launchers' option) or BO3_SKIP_INTRO is set.
bool VideoOptionsSkipIntro();

// First start: asks once whether to share this device's shader lists (share_shader_lists=1) or only receive (0); main thread.
void ShaderShareAsk();

// Idle frame rate: after idle_minutes (bo3recomp.ini [video], 0 = off, default 5) without any input the frame rate limit drops to idle_fps
// (15 / 30 / 60, default 30) and goes back to the configured limit at the next input. Called every input update (main thread).
void VideoOptionsIdleTick(bool inputActive);
