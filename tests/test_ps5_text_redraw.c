// PS5 sharp-text outline cache: broker-relative writes and marker removal, plus direct data-root reads.
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../runtime/nvn/text_redraw.c"

uint64_t SDL_GetTicksNS(void) { return 0; }
int SDL_GetNumLogicalCPUCores(void) { return 1; }
bool SDL_SetCurrentThreadPriority(SDL_ThreadPriority priority) { (void)priority; return true; }
#include "ps5_storage_mock.h"

static char g_root[256];
const char *rt_data_root(void) { return g_root; }

static void write_file(const char *path, const void *data, size_t size) {
    FILE *f = fopen(path, "wb");
    assert(f);
    assert(fwrite(data, 1, size, f) == size);
    assert(fclose(f) == 0);
}

int main(void) {
    snprintf(g_root, sizeof g_root, "/tmp/ps5-text-redraw-XXXXXX");
    assert(mkdtemp(g_root));

    TextSheetInfo info = {.font = TEXT_FONT_NORMAL, .cell_w = 8, .cell_h = 8, .cols = 1, .rows = 1, .name = "test sheet"};
    CellOutlines cells[1] = {0};
    SheetJob job = {.info = &info, .pw = 9, .ph = 9, .s = 2, .cells = cells};
    const uint64_t key = 0x123456789abcdef0ull;
    char expected[600];
    glyphs_path(expected, sizeof expected, "cache", key);

    // Store: encodes the outline cache in memory, makes the directory and replaces the broker-relative file.
    ps5_mock_reset();
    glyphs_store(&job, "cache", key);
    assert(ps5_mock_find(PS5_MOCK_MKDIR, "cache/text"));
    const Ps5MockCall *call = ps5_mock_find(PS5_MOCK_REPLACE, expected);
    assert(call && call->len == sizeof(GlyphsHeader));
    GlyphsHeader want = glyphs_header(&job, key, 0), got;
    memcpy(&got, call->data, sizeof got);
    assert(!memcmp(&got, &want, sizeof want));
    assert(memcmp(got.magic, "SWTG", 4) == 0 && got.key == key && got.ncells == 0);

    // Load a valid cache through the data root.
    char full[700], cache_dir[600], text_dir[600];
    snprintf(full, sizeof full, "%s/%s", g_root, expected);
    snprintf(cache_dir, sizeof cache_dir, "%s/cache", g_root);
    snprintf(text_dir, sizeof text_dir, "%s/cache/text", g_root);
    assert(mkdir(cache_dir, 0700) == 0);
    assert(mkdir(text_dir, 0700) == 0);
    write_file(full, &want, sizeof want);
    CellOutlines load_cells[1] = {0};
    SheetJob load_job = {.info = &info, .pw = 9, .ph = 9, .s = 2, .cells = load_cells};
    ps5_mock_reset();
    assert(glyphs_load(&load_job, "cache", key));
    assert(ps5_mock_calls() == 0);

    // Invalid cache content is removed through the broker, never through remove().
    write_file(full, "BAD", 3);
    ps5_mock_reset();
    CellOutlines bad_cells[1] = {0};
    SheetJob bad_job = {.info = &info, .pw = 9, .ph = 9, .s = 2, .cells = bad_cells};
    assert(!glyphs_load(&bad_job, "cache", key));
    assert(ps5_mock_find(PS5_MOCK_UNLINK, expected));

    unlink(full);
    rmdir(text_dir);
    rmdir(cache_dir);
    rmdir(g_root);
    puts("ps5 text_redraw storage test passed");
    return 0;
}
