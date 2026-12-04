#pragma once
#include "vk.h"

// AMD FidelityFX Super Resolution 1 (EASU upscaling + RCAS sharpening; MIT, runtime/src/gpu/fsr/): an
// alternative to the plain linear blit when the game renders below the screen's resolution.
//
// FsrRecord records the passes into `cmd` for the front buffer `src` (layout TRANSFER_SRC_OPTIMAL; its used part
// is srcW x srcH) and returns an image of dstW x dstH (layout TRANSFER_SRC_OPTIMAL) to blit 1:1, or
// VK_NULL_HANDLE when FSR is unavailable (the caller does the usual blit). `slot` = the frame in flight.
// sharpness: 0 = maximum RCAS sharpening, larger = less (stops); < 0 = RCAS off.
VkImage FsrRecord(VkCommandBuffer cmd, VkImageObj& src, uint32_t srcW, uint32_t srcH, uint32_t dstW, uint32_t dstH,
                  uint32_t slot, float sharpness);
