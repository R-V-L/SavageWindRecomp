// PS5 profiler writer: profile directory creation, swprof create/append/fsync all use broker-relative paths.
#define _GNU_SOURCE
#include <assert.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "../runtime/prof.h"
#include "ps5_storage_mock.h"

uint64_t plat_now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}
void plat_sleep_until_ns(uint64_t t) {
    while (plat_now_ns() < t) {
        struct timespec ts = {0, 200000};
        nanosleep(&ts, NULL);
    }
}
int kernel_running_threads(pthread_t *host, uint32_t *handle, uint64_t *entry, int max) {
    (void)host; (void)handle; (void)entry; (void)max;
    return 0;
}

static const char *wait_file(void) {
    char status[256];
    for (int i = 0; i < 400; i++) {
        prof_status(status, sizeof status);
        if (!strncmp(status, "idle", 4)) return prof_last_file();
        usleep(10000);
    }
    return "";
}

int main(void) {
    setenv("SAVAGEWIND_PROF_MB", "8", 1);
    setenv("SAVAGEWIND_PROF_SAMPLE", "0", 1);
    assert(prof_start());
    prof_frame(1);
    prof_stop();
    const char *path = wait_file();
    assert(path && *path);

    assert(ps5_mock_find(PS5_MOCK_MKDIR, "profile"));
    const Ps5MockCall *create = ps5_mock_find(PS5_MOCK_CREATE, path);
    assert(create);
    assert(!strncmp(path, "profile/swprof-", 15));
    assert(strlen(path) > 15 + 8 && !strcmp(path + strlen(path) - 7, ".swprof"));
    assert(ps5_mock_find(PS5_MOCK_STAT, path));
    const Ps5MockCall *append = ps5_mock_find(PS5_MOCK_APPEND, path);
    assert(append);
    assert(ps5_mock_find(PS5_MOCK_FSYNC, path));
    assert(ps5_mock_find(PS5_MOCK_UNLINK, path) == NULL);
    assert(ps5_mock_find(PS5_MOCK_REPLACE, path) == NULL);

    size_t size = 0;
    const unsigned char *data = ps5_mock_file_data(path, &size);
    assert(data && size >= 72 && !memcmp(data, "SWPROF01", 8));

    puts("ps5 prof storage test passed");
    return 0;
}
