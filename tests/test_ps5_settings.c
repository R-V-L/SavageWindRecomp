// PS5 settings loading must ignore desktop-only Discord/Achievements keys while reading ordinary keys.
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "../runtime/settings.h"
#include "../runtime/language.h"

const TextLanguage g_text_languages[] = {{"Auto", "", NULL}};
const int g_ntext_languages = 1;
const VoiceLanguage g_voice_languages[] = {{"Text", NULL}};
const int g_nvoice_languages = 1;

const char *rt_data_root(void) { return ""; }
bool bind_settings_load(const char *key, const char *value) { (void)key; (void)value; return false; }
void bind_settings_save(FILE *file) { (void)file; }
void bind_settings_begin(void) {}
void bind_settings_loaded(void) {}
const int g_light_colour_count = 2;
int *light_colour_fields(int kind) { (void)kind; static int fields[4]; return fields; }
const char *look_id(int i) { (void)i; return "off"; }
int look_index(const char *id) { (void)id; return 0; }
bool fsr3_upscaler_enabled(void) { return false; }
float winsize_refresh_rate(void) { return 60.0f; }
bool rtr_supported(void) { return false; }
int rt_storage_replace(const char *path, const void *data, size_t size) {
    (void)path; (void)data; (void)size;
    return 0;
}

int main(void) {
    char path[] = "/tmp/ps5-settings-XXXXXX";
    int fd = mkstemp(path);
    assert(fd >= 0);
    FILE *out = fdopen(fd, "w");
    assert(out);
    fputs("settings_version = 6\n"
          "discord_rpc = 1\n"
          "achievements = 1\n"
          "ach_popup_style = steam\n"
          "ach_progress_popups = 1\n"
          "manual_reward_claim = 1\n"
          "achievement_rewards = 1\n"
          "quick_drop = 1\n"
          "quick_sort = 1\n"
          "camera_keep_stealth = 1\n"
          "dpad_move = 1\n"
          "spin_waits = 1\n",
          out);
    assert(fclose(out) == 0);
    assert(setenv("SAVAGEWIND_SETTINGS", path, 1) == 0);

    // Wait spins are off by default on PS5 (override with spin_waits = 1 below).
    assert(g_settings.spin_waits == -1);
    assert(!settings_spin_waits());
    settings_load();

    // The desktop-only keys are skipped on PS5.
    assert(!g_settings.discord_rpc);
    assert(!g_settings.achievements);
    assert(g_settings.ach_popup_style == 0);
    assert(!g_settings.ach_progress_popups);
    assert(!g_settings.manual_reward_claim);
    assert(!g_settings.achievement_rewards);

    // Ordinary keys in the same file still load.
    assert(g_settings.quick_drop);
    assert(g_settings.quick_sort);
    assert(g_settings.camera_keep_stealth);
    assert(g_settings.dpad_move);
    assert(g_settings.spin_waits == 1 && settings_spin_waits());  // (platform default is off; ini can override)
    // Default is original glyph reconstruction; Open Sans is opt-in via sharp_text_font = 1.
    assert(!g_settings.sharp_text_font);
    // The verified-block cache showed no gain in console A/B runs; opt-in via package_read_cache = 1.
    assert(!g_settings.package_read_cache);

    unlink(path);
    puts("ps5 settings triage test passed");
    return 0;
}
