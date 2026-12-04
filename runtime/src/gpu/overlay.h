#pragma once
#include "volk.h"   // Vulkan functions loaded at runtime (Android: 1.3 entry points are not in libvulkan.so)
#include <string>
#include <vector>

// Text lines of the performance overlay (empty = hidden). Render thread.
void OverlaySetText(const std::vector<std::string>& lines);
// Copies the overlay into the swapchain image `target` (layout TRANSFER_DST) at the top left.
void OverlayRecord(VkCommandBuffer cmd, VkImage target, VkExtent2D extent);
// On-screen "OPCIONES" button (touch UI): drawn top right; its rectangle as a fraction of the
// screen for hit tests (x0, y0, x1, y1).
void OverlayButtonRecord(VkCommandBuffer cmd, VkImage target, VkExtent2D extent);
void OverlayButtonRect(float r[4]);
// Android: the gear can be moved (long press, then drag); x, y = the new centre as a fraction of the screen
void OverlayButtonDrag(float x, float y);
void OverlayButtonDragEnd();
// The game is presenting frames (Android: the loading screen over the game can go away).
void OverlayMarkReady();
// Shader / pipeline loading indicator (always on, no option): a small ring of orange dots turning in the bottom left corner, no box, no text.
// fraction < 0 hides it. Render thread.
void OverlayProgressSet(float fraction, const char* label);
void OverlayProgressRecord(VkCommandBuffer cmd, VkImage target, VkExtent2D extent);
bool OverlayProgressVisible();
// A line of text at the bottom centre on a dark plate (the shader preload before a match: "PRECARGA DE SHADERS 42%"); null / "" hides it. Any thread.
void OverlayBannerSet(const char* text);
void OverlayBannerRecord(VkCommandBuffer cmd, VkImage target, VkExtent2D extent);
