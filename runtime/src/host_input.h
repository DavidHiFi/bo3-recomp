#pragma once
#include <cstdint>
union SDL_Event;
struct SDL_Window;
void HostInputInit();
void HostInputEvent(const SDL_Event& e);
void HostInputUpdate();   // call regularly on the main thread
void HostInputSetWindow(SDL_Window* w);   // for relative mouse mode
void HostInputReleaseMouse();   // leave relative mouse mode (dialogs)
void HostInputNeutral();        // pad 0 back to rest (nothing pressed)
// Mouse look as view-angle deltas (degrees), applied by the game hook that computes the view
// angles each frame (mp/zm hooks.cpp). Returns false when there is nothing to apply.
bool HostInputTakeMouseAngles(float& dyaw, float& dpitch);
// Adds the mouse deltas to the user command angles (`cmd`) of the client state `clientState`.
void HostInputApplyMouseLook(uint32_t clientState, uint32_t cmd);
void HostInputSetMouseSens(float sens);
void HostInputMouseLookTrace(uint32_t clientState, uint32_t cmd);   // diagnostics
void HostInputApplyLookRates(uint32_t client);   // mouse look through the client look rates
void HostInputSetMouseRatio(float horizontalOverVertical);
// on-screen controller (Android VirtualPad / iOS touch view): buttons (XInput mask), axes -1..1 (up positive), triggers 0..1
void HostInputVirtualPad(uint32_t buttons, float lx, float ly, float rx, float ry, float lt, float rt);
void HostInputVirtualLook(float yawDeg, float pitchDeg);   // swipe to aim: degrees, right / down positive
bool HostInputPadConnected();                               // a physical gamepad is connected

// Model detail option: the distance scale of the game's static-model LODs (1 = the game's own, 4 = simplified earlier; see DvarSet)
void HostInputSetLodScale(float scale);
