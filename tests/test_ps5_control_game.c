// PS5 control `shot` command: removes the old target, asks the backend to save, then checks the broker-relative size.
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "../runtime/control_game.c"
#include "ps5_storage_mock.h"

struct ControlReply {
    bool failed;
    char path[256];
    int path_fields;
    int bytes;
    int bytes_fields;
    int fields;
};

static bool g_shot_ok;

void control_fail(ControlReply *r, const char *fmt, ...) {
    (void)fmt;
    r->failed = true;
}
void control_field_str(ControlReply *r, const char *key, const char *value) {
    if (!strcmp(key, "path")) {
        snprintf(r->path, sizeof r->path, "%s", value);
        r->path_fields++;
    }
    r->fields++;
}
void control_field_int(ControlReply *r, const char *key, int64_t value) {
    if (!strcmp(key, "bytes")) {
        r->bytes = (int)value;
        r->bytes_fields++;
    }
    r->fields++;
}
void control_field_num(ControlReply *r, const char *key, double value) {
    (void)key; (void)value; r->fields++;
}
void control_field_bool(ControlReply *r, const char *key, bool value) {
    (void)key; (void)value; r->fields++;
}
void control_text(ControlReply *r, const char *fmt, ...) { (void)fmt; r->fields++; }
void control_copy(ControlReply *r, const char *text) { (void)text; r->fields++; }
void control_prof_frame(uint64_t frame) { (void)frame; }
void control_tp_frame(uint64_t frame) { (void)frame; }
uint64_t renderer_present_count(void) { return 77; }
bool control_shot_now(const char *path) {
    if (!g_shot_ok) return false;
    return rt_storage_replace(path, "PNGDATA", 7) == 0;
}
void test_warp_set_hour(float hour) { (void)hour; }
void test_warp_hold_hour(float hour) { (void)hour; }
float test_warp_hour(bool *held) { (void)held; return -1; }

int main(void) {
    assert(shot_path_ok("screenshots/shot.png"));
    assert(!shot_path_ok("../shot.png"));
    assert(!shot_path_ok("/tmp/shot.png"));
    assert(!shot_path_ok("shot.jpg"));

    ControlReply r = {0};
    char *ok_argv[] = {"shot", "screenshots/shot.png"};
    ps5_mock_reset();
    g_shot_ok = true;
    cmd_shot(2, ok_argv, &r);
    assert(!r.failed && r.path_fields == 1 && r.bytes_fields == 1);
    assert(!strcmp(r.path, "screenshots/shot.png") && r.bytes == 7);
    assert(ps5_mock_find(PS5_MOCK_UNLINK, "screenshots/shot.png"));
    assert(ps5_mock_find(PS5_MOCK_REPLACE, "screenshots/shot.png"));
    const Ps5MockCall *stat = ps5_mock_find(PS5_MOCK_STAT, "screenshots/shot.png");
    assert(stat);

    ControlReply failed = {0};
    ps5_mock_reset();
    g_shot_ok = false;
    cmd_shot(2, ok_argv, &failed);
    assert(failed.failed);
    assert(ps5_mock_find(PS5_MOCK_UNLINK, "screenshots/shot.png"));
    assert(ps5_mock_find(PS5_MOCK_REPLACE, "screenshots/shot.png") == NULL);
    assert(ps5_mock_find(PS5_MOCK_STAT, "screenshots/shot.png") == NULL);

    ControlReply invalid = {0};
    char *bad_argv[] = {"shot", "../bad.png"};
    ps5_mock_reset();
    g_shot_ok = true;
    cmd_shot(2, bad_argv, &invalid);
    assert(invalid.failed && ps5_mock_calls() == 0);

    puts("ps5 control_game storage test passed");
    return 0;
}
