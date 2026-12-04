#pragma once
// Platform choices of the build (Android: on-screen options button, physical gamepad only).
// BO3_TOUCH_UI=1 / BO3_GAMEPAD_ONLY=1 enable them on the desktop for testing.
#include <cstdlib>
#ifdef __APPLE__
#include <TargetConditionals.h>
#endif

inline bool PlatformTouchUi()
{
#ifdef __ANDROID__
    return true;
#else
    static const bool on = getenv("BO3_TOUCH_UI") != nullptr;
    return on;
#endif
}

inline bool PlatformGamepadOnly()
{
#ifdef __ANDROID__
    return true;
#else
    static const bool on = getenv("BO3_GAMEPAD_ONLY") != nullptr;
    return on;
#endif
}

// Phone / tablet builds: fingers drive an on-screen controller, so the mouse events SDL makes up from touches are not a mouse.
inline bool PlatformTouchBuild()
{
#if defined(__ANDROID__) || (defined(__APPLE__) && TARGET_OS_IPHONE)
    return true;
#else
    static const bool on = getenv("BO3_GAMEPAD_ONLY") != nullptr;
    return on;
#endif
}
