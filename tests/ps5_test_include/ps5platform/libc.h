// Minimal declarations for host tests that compile runtime code with -D__PROSPERO__.
// The console implementation of these lives in the pinned payload SDK's libc.
#pragma once
#include <stddef.h>
#include <stdio.h>

FILE *ps5_open_memstream(char **buffer, size_t *size);
