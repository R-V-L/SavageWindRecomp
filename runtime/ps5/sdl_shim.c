// SDL_GetError and the timer of the kept code. The audio device is runtime/ps5/audio.c, the window and events
// runtime/ps5/window.c, the input devices runtime/ps5/input.c.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "sdl_shim.h"
#include "../platform.h"
#include "../storage_ps5.h"
#include <stdatomic.h>

static _Atomic(const char *) g_error = "";
void ps5_sdl_error(const char *text) { atomic_store(&g_error, text); }
const char *SDL_GetError(void) { return atomic_load(&g_error); }

uint64_t SDL_GetTicks(void) { return plat_now_ns() / 1000000ull; }
SDL_Window *SDL_CreateWindowWithProperties(SDL_PropertiesID props) { (void)props; return NULL; }  // (the PS5 makes its one window directly)
void SDL_DelayNS(uint64_t ns) { if (ns) plat_sleep_until_ns(plat_now_ns() + ns); }
const char *SDL_GetHint(const char *name) { (void)name; return ""; }
bool SDL_SetHintWithPriority(const char *name, const char *value, SDL_HintPriority priority) {
    (void)name; (void)value; (void)priority;
    return true;
}

SDL_Thread *SDL_CreateThread(int (*fn)(void *), const char *name, void *data) {
    (void)fn; (void)name; (void)data;
    return NULL;  // (the PS5 title has no desktop boot-picture thread: its own startup splash is runtime/platform/main_ps5.c)
}
void SDL_DetachThread(SDL_Thread *thread) { (void)thread; }
const char *SDL_GetPlatform(void) { return "PS5"; }
bool SDL_SetCurrentThreadPriority(SDL_ThreadPriority priority) { (void)priority; return true; }
bool SDL_CreateDirectory(const char *path) { return rt_storage_mkdirs(path) == 0; }
bool SDL_LoadWAV(const char *path, SDL_AudioSpec *spec, uint8_t **audio_buf, uint32_t *audio_len) {
    (void)path; (void)spec; (void)audio_buf; (void)audio_len;
    return false;  // (no WAV decoder in the PS5 shim: achievements_sound.c's synthesized/sound-bank sound is used)
}
void SDL_CPUPauseInstruction(void) {
#if defined(__x86_64__) || defined(__i386__)
    __builtin_ia32_pause();
#endif
}

bool SDL_ResetHint(const char *name) { (void)name; return true; }
int SDL_strcasecmp(const char *a, const char *b) {
    for (;;) {
        unsigned char ca = (unsigned char)*a++, cb = (unsigned char)*b++;
        if (ca >= 'A' && ca <= 'Z') ca += 'a' - 'A';
        if (cb >= 'A' && cb <= 'Z') cb += 'a' - 'A';
        if (ca != cb) return (int)ca - (int)cb;
        if (!ca) return 0;
    }
}
char *SDL_strrchr(const char *s, int c) {
    const char *last = NULL;
    for (;; s++) {
        if (*s == (char)c) last = s;
        if (!*s) break;
    }
    return (char *)last;
}
bool SDL_GetPathInfo(const char *path, SDL_PathInfo *info) {
    (void)path;
    if (info) *info = (SDL_PathInfo){0};
    return false;
}
SDL_EnumerationResult SDL_EnumerateDirectory(const char *path, SDL_EnumerateDirectoryCallback callback, void *userdata) {
    (void)path; (void)callback; (void)userdata;
    return SDL_ENUM_SUCCESS;
}
