// Native PS5 performance overlay (runtime/ps5/perf_overlay.cpp): renders the panel on the CPU when its numbers change;
// runtime/nvn/vulkan/device.c uploads the pixels and copies them into the presented window image.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Returns the cached panel for a window image of target_w x target_h. pixels: 4 bytes per pixel, row 0 top, in the
// target's channel order (bgra true: B8G8R8A8; false: R8G8B8A8). margin: preferred distance from the top/right edges.
// false when the overlay is Off or the panel cannot be made. generation advances whenever pixels change.
bool ps5_perf_overlay_get(int target_w, int target_h, bool bgra, const uint8_t **pixels, int *w, int *h,
                          int *margin, uint32_t *generation);
void ps5_perf_overlay_reset(void);

#ifdef __cplusplus
}
#endif
