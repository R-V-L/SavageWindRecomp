// AMD's FSR API (runtime/nvn/vulkan/fsr_api.h) on the PS5: the title has no DL loader for AMD's PC DLLs and the port
// uses the built-in FidelityFX FSR 3.1 (runtime/nvn/vulkan/fsr3.cpp) and MihawkGen (mihawk.cpp). Every probe answers
// as the desktop does without the DLLs.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../nvn/vulkan/fsr_api.h"
extern "C" {
#include "../nvn/output_scale.h"
}

extern "C" {
bool fsr_api_present(void) { return false; }
void fsr_api_probe(VkDevice dev, VkPhysicalDevice phys) { (void)dev; (void)phys; }
bool fsr_api_has(int major) { (void)major; return false; }
bool fsr_api_usable(int major) { (void)major; return false; }
bool fsr_api_dispatch(const Fsr3Dispatch *d, int major) { (void)d; (void)major; return false; }
void fsr_api_destroy(void) {}
void fsr_api_image_gone(VkImage image) { (void)image; }
bool fsr4_available(void) { return false; }
int fsr4_state(void) { return FSR4_NOT_AMD; }
bool fsr3_api_wanted(void) { return false; }
}
