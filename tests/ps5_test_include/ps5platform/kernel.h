// Minimal PS5 kernel declarations for host tests without the console SDK.
#pragma once
#include <stddef.h>
#include <stdint.h>

#define PS5_KERNEL_PROT_CPU_READ 0x01
#define PS5_KERNEL_PROT_CPU_WRITE 0x02
#define PS5_KERNEL_DIRECT_ALIGNMENT ((size_t)0x10000)

int32_t sceKernelQueryMemoryProtection(void *address, void **start, void **end, uint32_t *protection);
