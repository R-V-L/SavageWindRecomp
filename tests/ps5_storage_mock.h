// Recording mock of the PS5 storage broker client, for host tests of runtime/storage_ps5.c and its callers.
#pragma once
#include <stddef.h>
#include <stdint.h>

typedef enum {
    PS5_MOCK_MKDIR,
    PS5_MOCK_CREATE,
    PS5_MOCK_CREATE_EXCLUSIVE,
    PS5_MOCK_REPLACE,
    PS5_MOCK_APPEND,
    PS5_MOCK_PWRITE,
    PS5_MOCK_PREAD,
    PS5_MOCK_STAT,
    PS5_MOCK_FSYNC,
    PS5_MOCK_UNLINK,
    PS5_MOCK_RENAME,
    PS5_MOCK_RMDIR,
    PS5_MOCK_TRUNCATE,
} Ps5MockOp;

typedef struct {
    Ps5MockOp op;
    char path[512];
    char path2[512];       // rename destination only
    uint64_t offset;
    const unsigned char *data;  // malloc'd copy for writes/replace/append
    size_t len;
} Ps5MockCall;

void ps5_mock_reset(void);
int ps5_mock_calls(void);
const Ps5MockCall *ps5_mock_call(int index);
int ps5_mock_count(Ps5MockOp op);
const Ps5MockCall *ps5_mock_find(Ps5MockOp op, const char *path);
const Ps5MockCall *ps5_mock_find_prefix(Ps5MockOp op, const char *prefix);
uint64_t ps5_mock_file_size(const char *path);
const unsigned char *ps5_mock_file_data(const char *path, size_t *size);
