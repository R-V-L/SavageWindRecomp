// In-process broker mock: records every RPC and emulates the small persistent files the tests touch.
#include "ps5_storage_mock.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../ps5/storagebroker/client.h"

#define MOCK_MAX_CALLS 4096
#define MOCK_MAX_FILES 64
#define MOCK_MAX_FILE_BYTES (1u << 20)

static Ps5MockCall g_calls[MOCK_MAX_CALLS];
static int g_ncalls;

static struct {
    char path[512];
    unsigned char *data;
    size_t len, cap;
} g_files[MOCK_MAX_FILES];

static void free_calls(void) {
    for (int i = 0; i < g_ncalls; i++) free((void *)g_calls[i].data);
    memset(g_calls, 0, sizeof g_calls);
    g_ncalls = 0;
}

static void free_files(void) {
    for (int i = 0; i < MOCK_MAX_FILES; i++) {
        free(g_files[i].data);
        memset(&g_files[i], 0, sizeof g_files[i]);
    }
}

void ps5_mock_reset(void) {
    free_calls();
    free_files();
}

static Ps5MockCall *record(Ps5MockOp op, const char *path, const char *path2, uint64_t offset,
                           const void *data, size_t len) {
    if (g_ncalls >= MOCK_MAX_CALLS) return NULL;
    Ps5MockCall *c = &g_calls[g_ncalls++];
    memset(c, 0, sizeof *c);
    c->op = op;
    snprintf(c->path, sizeof c->path, "%s", path ? path : "");
    if (path2) snprintf(c->path2, sizeof c->path2, "%s", path2);
    c->offset = offset;
    c->len = len;
    if (data && len) {
        unsigned char *copy = malloc(len);
        if (copy) memcpy(copy, data, len);
        c->data = copy;
    }
    return c;
}

int ps5_mock_calls(void) { return g_ncalls; }
const Ps5MockCall *ps5_mock_call(int index) {
    return index >= 0 && index < g_ncalls ? &g_calls[index] : NULL;
}
int ps5_mock_count(Ps5MockOp op) {
    int n = 0;
    for (int i = 0; i < g_ncalls; i++) n += g_calls[i].op == op;
    return n;
}
const Ps5MockCall *ps5_mock_find(Ps5MockOp op, const char *path) {
    for (int i = g_ncalls - 1; i >= 0; i--)
        if (g_calls[i].op == op && !strcmp(g_calls[i].path, path)) return &g_calls[i];
    return NULL;
}
const Ps5MockCall *ps5_mock_find_prefix(Ps5MockOp op, const char *prefix) {
    size_t n = strlen(prefix);
    for (int i = g_ncalls - 1; i >= 0; i--)
        if (g_calls[i].op == op && !strncmp(g_calls[i].path, prefix, n)) return &g_calls[i];
    return NULL;
}

static int file_find(const char *path) {
    for (int i = 0; i < MOCK_MAX_FILES; i++)
        if (g_files[i].path[0] && !strcmp(g_files[i].path, path)) return i;
    return -1;
}
static int file_slot(const char *path) {
    int i = file_find(path);
    if (i >= 0) return i;
    for (i = 0; i < MOCK_MAX_FILES; i++)
        if (!g_files[i].path[0]) {
            snprintf(g_files[i].path, sizeof g_files[i].path, "%s", path);
            return i;
        }
    return -1;
}
static int file_resize(int slot, size_t len) {
    if (slot < 0 || len > MOCK_MAX_FILE_BYTES) return -ENOSPC;
    if (len > g_files[slot].cap) {
        size_t cap = g_files[slot].cap ? g_files[slot].cap : 256;
        while (cap < len) cap *= 2;
        unsigned char *p = realloc(g_files[slot].data, cap);
        if (!p) return -ENOMEM;
        g_files[slot].data = p;
        g_files[slot].cap = cap;
    }
    if (len > g_files[slot].len) memset(g_files[slot].data + g_files[slot].len, 0, len - g_files[slot].len);
    g_files[slot].len = len;
    return 0;
}
static int file_remove(const char *path) {
    int i = file_find(path);
    if (i < 0) return -ENOENT;
    free(g_files[i].data);
    memset(&g_files[i], 0, sizeof g_files[i]);
    return 0;
}

uint64_t ps5_mock_file_size(const char *path) {
    int i = file_find(path);
    return i >= 0 ? g_files[i].len : 0;
}
const unsigned char *ps5_mock_file_data(const char *path, size_t *size) {
    int i = file_find(path);
    if (i < 0) {
        if (size) *size = 0;
        return NULL;
    }
    if (size) *size = g_files[i].len;
    return g_files[i].data;
}

int sb_connect(struct sb_client *client) {
    client->fd = 1;
    client->server_version = SB_VERSION;
    return 0;
}
int sb_connect_version(struct sb_client *client, uint32_t version) {
    (void)version;
    return sb_connect(client);
}
void sb_close(struct sb_client *client) {
    client->fd = -1;
    client->server_version = 0;
}
int sb_create(struct sb_client *client, const char *path) {
    (void)client;
    record(PS5_MOCK_CREATE, path, NULL, 0, NULL, 0);
    int slot = file_slot(path);
    return slot < 0 ? -ENOSPC : file_resize(slot, 0);
}
int sb_create_exclusive(struct sb_client *client, const char *path) {
    (void)client;
    record(PS5_MOCK_CREATE_EXCLUSIVE, path, NULL, 0, NULL, 0);
    if (file_find(path) >= 0) return -EEXIST;
    int slot = file_slot(path);
    return slot < 0 ? -ENOSPC : file_resize(slot, 0);
}
int sb_replace(struct sb_client *client, const char *path, const void *data, uint32_t length) {
    (void)client;
    record(PS5_MOCK_REPLACE, path, NULL, 0, data, length);
    int slot = file_slot(path);
    if (slot < 0) return -ENOSPC;
    int rc = file_resize(slot, length);
    if (rc) return rc;
    if (length) memcpy(g_files[slot].data, data, length);
    return 0;
}
int sb_append(struct sb_client *client, const char *path, const void *data, uint32_t length) {
    (void)client;
    record(PS5_MOCK_APPEND, path, NULL, 0, data, length);
    int slot = file_slot(path);
    if (slot < 0) return -ENOSPC;
    size_t old = g_files[slot].len;
    int rc = file_resize(slot, old + length);
    if (rc) return rc;
    if (length) memcpy(g_files[slot].data + old, data, length);
    return (int)length;
}
int sb_pwrite(struct sb_client *client, const char *path, const void *data, uint32_t length, uint64_t offset) {
    (void)client;
    record(PS5_MOCK_PWRITE, path, NULL, offset, data, length);
    if (offset > MOCK_MAX_FILE_BYTES || length > MOCK_MAX_FILE_BYTES - offset) return -ENOSPC;
    int slot = file_slot(path);
    if (slot < 0) return -ENOSPC;
    size_t end = (size_t)offset + length;
    int rc = file_resize(slot, end > g_files[slot].len ? end : g_files[slot].len);
    if (rc) return rc;
    if (length) memcpy(g_files[slot].data + offset, data, length);
    return (int)length;
}
int sb_pread(struct sb_client *client, const char *path, void *data, uint32_t length, uint64_t offset) {
    (void)client;
    record(PS5_MOCK_PREAD, path, NULL, offset, NULL, length);
    int slot = file_find(path);
    if (slot < 0) return -ENOENT;
    if (offset >= g_files[slot].len) return 0;
    size_t n = g_files[slot].len - (size_t)offset;
    if (n > length) n = length;
    memcpy(data, g_files[slot].data + offset, n);
    return (int)n;
}
int sb_stat(struct sb_client *client, const char *path, uint64_t *size) {
    (void)client;
    record(PS5_MOCK_STAT, path, NULL, 0, NULL, 0);
    int slot = file_find(path);
    if (slot < 0) return -ENOENT;
    *size = g_files[slot].len;
    return 0;
}
int sb_unlink(struct sb_client *client, const char *path) {
    (void)client;
    record(PS5_MOCK_UNLINK, path, NULL, 0, NULL, 0);
    return file_remove(path);
}
int sb_mkdir(struct sb_client *client, const char *path) {
    (void)client;
    record(PS5_MOCK_MKDIR, path, NULL, 0, NULL, 0);
    return 0;
}
int sb_rmdir(struct sb_client *client, const char *path) {
    (void)client;
    record(PS5_MOCK_RMDIR, path, NULL, 0, NULL, 0);
    (void)path;
    return 0;
}
int sb_fsync(struct sb_client *client, const char *path) {
    (void)client;
    record(PS5_MOCK_FSYNC, path, NULL, 0, NULL, 0);
    return file_find(path) >= 0 ? 0 : -ENOENT;
}
int sb_rename(struct sb_client *client, const char *from, const char *to) {
    (void)client;
    record(PS5_MOCK_RENAME, from, to, 0, NULL, 0);
    int src = file_find(from), dst = file_find(to);
    if (src < 0) return -ENOENT;
    if (dst >= 0) {
        free(g_files[dst].data);
        memset(&g_files[dst], 0, sizeof g_files[dst]);
    }
    int slot = file_slot(to);
    if (slot < 0) return -ENOSPC;
    g_files[slot] = g_files[src];
    memset(&g_files[src], 0, sizeof g_files[src]);
    return 0;
}
int sb_truncate(struct sb_client *client, const char *path, uint64_t size) {
    (void)client;
    record(PS5_MOCK_TRUNCATE, path, NULL, 0, NULL, 0);
    int slot = file_find(path);
    if (slot < 0) return -ENOENT;
    return file_resize(slot, (size_t)size);
}
int sb_list(struct sb_client *client, const char *path, void *buffer, uint32_t capacity) {
    (void)client; (void)path; (void)buffer; (void)capacity;
    return -ENOSYS;
}
int sb_repair(struct sb_client *client, struct sb_repair_stats *stats) {
    (void)client;
    memset(stats, 0, sizeof *stats);
    return 0;
}
int sb_install_home_art(struct sb_client *client, enum sb_home_art_kind kind, const void *data, uint32_t length) {
    (void)client; (void)kind; (void)data; (void)length;
    return -ENOSYS;
}
int sb_remove_home_backgrounds(struct sb_client *client) {
    (void)client;
    return -ENOSYS;
}
int sb_get_video_mode(struct sb_client *client, int *mode) {
    (void)client; (void)mode;
    return -ENOSYS;
}
int sb_quit(struct sb_client *client) {
    (void)client;
    return 0;
}
int sb_package_open(struct sb_client *client, const char *relative_import_path) {
    (void)client; (void)relative_import_path;
    return -ENOSYS;
}
int sb_package_read(struct sb_client *client, void *data, uint32_t length, uint64_t offset) {
    (void)client; (void)data; (void)length; (void)offset;
    return -ENOSYS;
}
