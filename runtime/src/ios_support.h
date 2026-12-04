// iOS glue (ios_support.mm, zip_zlib.cpp): file picking, fonts, folders, unzip. Compiled only for iOS (BO3_IOS).
#pragma once
#ifdef BO3_IOS
#include <string>
struct SDL_Window;
// The Files app picker (UIDocumentPicker). Same callback shape as SDL's dialogs: the chosen paths (null
// terminated list, empty when cancelled). The files are opened in place (security-scoped access is kept).
void IosPickFiles(bool folder, bool many, void (*callback)(void* user, const char* const* list, int filter), void* user);
std::string IosFontPath(bool bold);   // a font file for stb_truetype ("" = none found)
std::string IosDocumentsDir();        // the app's Documents folder (visible in the Files app)
bool IosUnzip(const std::string& zip, const std::string& dst);   // zlib (stored + deflate, no zip64)
// The on-screen controller (translucent UIKit view over the game: sticks, buttons, swipe to aim); hides itself
// while a physical gamepad is connected (bo3recomp.ini onscreen_pad=auto|1|0)
void IosVirtualPadInit(SDL_Window* window);
// In-game options (video_options.cpp): the OPCIONES button over the game and the glass panel it opens (blocks until closed;
// v = { scale, FPS counter, FPS limit, pad mode (out: 0 auto / 1 on / 2 off), shadows, light shaders, FSR })
void IosOptionsButtonInit(SDL_Window* window);
// Home Screen quick actions (long press on the app icon: Zombies / Multijugador, tools/ios/Info.plist.in). Returns the one that
// started this run (0 none, 1 Zombies, 2 Multiplayer) and forgets it. A quick action that arrives while the game runs
// (app in the background) for the other game writes mode.txt + mode_autoplay and ends the app: it starts that game the next time
// it is opened (a process runs one game).
int IosLaunchShortcut();
bool IosOptionsPanel(float* v, int padMode, int online);
// An external screen (AirPlay mirroring, HDMI): a window of its own on that screen with a CAMetalLayer, which the game's Vulkan surface is
// made on, so the TV shows the game at its own resolution while the phone keeps its black window with the controller. Returns the layer
// (null: only one screen); screens = how many UIScreens the system lists. Call on the main thread or from any (it hops to it).
void* IosExternalMetalLayer(int* screens);
bool IosHasExternalScreen();        // an AirPlay / HDMI screen is connected (cheap; any thread)
bool IosExternalWindowOk();         // the game's window is still on a connected external screen (the system may drop it when the app is left)
void IosExternalRelease();          // takes the game's window off the external screen (it was disconnected)
#endif
