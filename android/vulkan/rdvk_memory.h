#pragma once
#include <stdint.h>

/* Cold-start policy. Capacities are MiB, shadow dimensions are pixels. */
enum {
    PREY_SMALL_RAM_KIB = 10 * 1024 * 1024,
    PREY_SMALL_DEDICATED_MB = 1024, PREY_SMALL_SHARED_MB = 1024,
    PREY_DEFAULT_DEDICATED_MB = 2048, PREY_DEFAULT_SHARED_MB = 4096,
    PREY_TEXTURE_POOL_MB = 192, PREY_SHADOW_POOL_PX = 512, PREY_SHADOW_MAX_PX = 512,
    PREY_MEM_PERIOD_SEC = 10,
    RDVK_MEMORY_TYPES = 32, RDVK_MEMORY_HEAPS = 16
};

typedef struct {
    long memtotal_kib;
    int constrained, dedicated_mb, shared_mb, texture_mb, shadow_pool, shadow_max, period_sec;
} prey_memory_budget;

/* Publish the immutable layout with a release store to type_count. All changing
 * counters are accessed with relaxed atomics by both sides of the DSO boundary. */
typedef struct {
    uint32_t type_count, heap_count, heap_of[RDVK_MEMORY_TYPES];
    uint64_t type_bytes[RDVK_MEMORY_TYPES], images, buffers;
} rdvk_memory_stats;

extern prey_memory_budget prey_budget;
extern rdvk_memory_stats prey_gpu_memory;
