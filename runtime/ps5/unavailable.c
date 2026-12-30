// Boundaries for subsystems not linked into the PS5 title yet: the overlay menu and the desktop's performance
// overlay. Each answers as the desktop runtime does with no such device or feature.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../rt.h"
#include "../version.h"
#include "../perfmon.h"
#include "../ui/menu.h"
#include "../nvn/vulkan/framegen.h"
#include <SDL3/SDL.h>
#include "../services/save_profiles.h"
#include "../settings.h"
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

const char *rt_version(void) { return SW_VERSION; }

// The PS5 has its own benchmark runtime (runtime/benchmark_ps5.c) and never mutes sound for a desktop run.
bool bench_muted(void) { return false; }

// ---- save profiles (runtime/services/save_profiles.c, runtime/services/save_convert.c: desktop Saves tab and
// Configuration). The PS5 title has no profile UI or direct-write access to its data root (D12: the storage broker
// writes); fs.c and game_flags.c only need the session's save folder. Keep SAVAGEWIND_SAVE_DIR (tests) and the
// save_dir setting, else the default "save" folder relative to the broker's data root.
const char *sp_session_save_dir(void) {
    const char *e = getenv("SAVAGEWIND_SAVE_DIR");
    if (e && *e) return e;
    if (g_settings.save_dir[0]) return g_settings.save_dir;
    return "save";
}

// ---- the desktop boot picture (runtime/ui/launcher.mm, vulkan/device.c boot_splash_start): the PS5 title has its own
// startup splash (runtime/platform/main_ps5.c ps5_startup_splash_start) and no launcher
void boot_splash_open(void) {}
bool boot_splash_active(void) { return false; }
void boot_splash_draw(void *cmd, uint32_t w, uint32_t h, float alpha) { (void)cmd; (void)w; (void)h; (void)alpha; }
void boot_splash_close(void) {}

// ---- desktop FSR 3 frame-interpolation entry points (runtime/nvn/vulkan/framegen.cpp; the PS5 links mihawk.cpp as
// g_fg_backend and exec.c never takes the non-Mihawk branch). Keep the shared renderer linkable.
bool fg_dispatch(VkCommandBuffer cb, const FgConfig *c, const FgFrame *f) { (void)cb; (void)c; (void)f; return false; }
void fg_destroy(void) {}

// ---- the input devices are runtime/ps5/input.c behind runtime/hle/input.c and bindings.c (as on desktop); the
// button prompts runtime/nvn/glyphs.c; Savage Wind's Options pages runtime/ui/game_options.mm
bool bind_capture_event(const SDL_Event *e);  // runtime/hle/bindings.c
bool game_options_input_hold(void);           // runtime/ui/game_options.mm
int ps5_keyboard_is_open(void);               // runtime/ps5/keyboard.c

// ---- the overlay menu (runtime/ui/menu.mm, ImGui; opened with keys): none, and the display plane takes no requests.
// A binding capture (the game's Options screen) still takes the press first, as the menu's event handler does, and
// the game gets no input while it runs. F10 cycles the native performance overlay (Off / FPS / Full) unless a text
// field or binding capture has the keyboard, as in the desktop menu.
bool menu_handle_event(const SDL_Event *e) {
    if (bind_capture_event(e)) return true;
    if (e->type == SDL_EVENT_KEY_DOWN && !e->key.repeat && e->key.scancode == SDL_SCANCODE_F10 &&
        !ps5_keyboard_is_open() && !game_options_input_hold()) {
        g_settings.perf_overlay = (g_settings.perf_overlay + 1) % 3;
        settings_save();
        return true;
    }
    return false;
}
bool menu_is_open(void) { return false; }
bool menu_input_captured(void) { return ps5_keyboard_is_open() || game_options_input_hold(); }
bool menu_cursor_free(void) { return false; }  // (no Esc to free a cursor: the mouse always turns the camera)
void menu_apply_window_requests(void *window) { (void)window; }
void menu_render(void *cmd, uint32_t target_w, uint32_t target_h) { (void)cmd; (void)target_w; (void)target_h; }
bool menu_render_needed(void) { return false; }
void menu_test_open(void) {}
void menu_test_close(void) {}
void menu_open_page(int id) { (void)id; }
bool menu_size_list_up(void) { return false; }
// Window size's list: the PS5 Video page has no Window size row (runtime/ps5/video_page.cpp)
void menu_size_list_open(void) { LOG("[options] no window size list on the PS5\n"); }
// Native save history's notice (runtime/services/native_save_history.c, runtime/ui/menu.mm): the PS5 title has no
// in-game ImGui notice; the service logs the failed arm.
void rt_native_history_bad_checkpoint(void) { LOG("[native-history] the checkpoint could not be loaded\n"); }
