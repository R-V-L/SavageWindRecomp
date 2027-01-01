// PS5 game_flags reads option.sav directly under the data root and writes it via the broker's relative path.
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../runtime/game_flags.h"
#include "../runtime/game_sites.h"
#include "../runtime/hle.h"
#include "../runtime/settings.h"
#include "ps5_storage_mock.h"

GameSites g_site;
Cpu *kernel_current_cpu(void) { return NULL; }
void guest_call(Cpu *c, uint64_t addr) { (void)c; (void)addr; }

static char g_root[256];
static char g_save[512];
Settings g_settings;
void settings_save(void) {}

const char *rt_data_root(void) { return g_root; }
const char *sp_session_save_dir(void) { return g_save; }
bool ach_live_flag(uint32_t hash, uint64_t *obj, bool *s32) {
    (void)hash; (void)obj; (void)s32;
    return false;
}

static uint32_t crc32_of(const char *s) {
    uint32_t c = 0xffffffffu;
    for (; *s; s++) {
        c ^= (uint8_t)*s;
        for (int k = 0; k < 8; k++) c = c & 1 ? (c >> 1) ^ 0xedb88320u : c >> 1;
    }
    return ~c;
}

int main(void) {
    snprintf(g_root, sizeof g_root, "/tmp/ps5-game-flags-XXXXXX");
    assert(mkdtemp(g_root));
    snprintf(g_save, sizeof g_save, "%s/save", g_root);
    assert(mkdir(g_save, 0700) == 0);
    char slot_dir[768];
    snprintf(slot_dir, sizeof slot_dir, "%s/save_0", g_save);
    assert(mkdir(slot_dir, 0700) == 0);

    char option_path[768];
    snprintf(option_path, sizeof option_path, "%s/option.sav", slot_dir);
    FILE *f = fopen(option_path, "wb");
    assert(f);
    uint32_t header[3] = {0x4730u, 0xffffffffu, 1u};
    uint32_t pair[2] = {crc32_of("CameraRLReverse"), 0u};
    assert(fwrite(header, sizeof header, 1, f) == 1);
    assert(fwrite(pair, sizeof pair, 1, f) == 1);
    assert(fclose(f) == 0);

    ps5_mock_reset();
    assert(game_opt_get(GOPT_INVERT_X) == 0);
    assert(ps5_mock_calls() == 0);  // the read is a direct data-root read

    game_opt_set(GOPT_INVERT_X, 1);
    const Ps5MockCall *call = ps5_mock_find(PS5_MOCK_PWRITE, "save/save_0/option.sav");
    assert(call && call->offset == 16 && call->len == 4);
    uint32_t value = 0;
    memcpy(&value, call->data, 4);
    assert(value == 1);

    // An absolute save directory outside the data root is not turned into a broker write.
    ps5_mock_reset();
    char outside[] = "/tmp/ps5-outside-save-XXXXXX";
    assert(mkdtemp(outside));
    snprintf(g_save, sizeof g_save, "%s", outside);
    char outside_slot[768], outside_option[768];
    snprintf(outside_slot, sizeof outside_slot, "%s/save_0", g_save);
    mkdir(outside_slot, 0700);
    snprintf(outside_option, sizeof outside_option, "%s/option.sav", outside_slot);
    f = fopen(outside_option, "wb");
    assert(f);
    assert(fwrite(header, sizeof header, 1, f) == 1);
    assert(fwrite(pair, sizeof pair, 1, f) == 1);
    assert(fclose(f) == 0);
    game_opt_set(GOPT_INVERT_X, 1);
    assert(ps5_mock_find(PS5_MOCK_PWRITE, "save/save_0/option.sav") == NULL);
    unlink(outside_option);
    rmdir(outside_slot);
    rmdir(outside);

    unlink(option_path);
    rmdir(slot_dir);
    rmdir(g_save);
    rmdir(g_root);
    puts("ps5 game_flags storage test passed");
    return 0;
}
