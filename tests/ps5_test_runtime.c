// Shared host-side PS5 runtime stubs: the SDK's memory stream, log sink and LOG budget symbols.
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>

uint64_t rt_log_bytes;  // (rt.h's LOG: runtime/dispatch.c)
void rt_log_capped(void) {}

FILE *ps5_open_memstream(char **buffer, size_t *size) {
    return open_memstream(buffer, size);
}

void ps5_logf(const char *format, ...) {
    va_list ap;
    va_start(ap, format);
    vfprintf(stderr, format, ap);
    va_end(ap);
}
