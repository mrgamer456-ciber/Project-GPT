#include "mem.h"

#include <malloc.h>
#include <stdlib.h>

// The PS2 has 32MB. After the program and the renderer's buffers about 24MB is free, enough for
// the full-detail assets on most maps (map.c falls back to .low files when a big one doesn't fit).
#define HIGH_TIER_MIN_BYTES (18u * 1024u * 1024u)

static size_t g_total;
static MemTier g_tier;

static size_t largest_block(void) {
    size_t lo = 0, hi = 32u * 1024u * 1024u;
    while (hi - lo > 64u * 1024u) {
        size_t mid = lo + (hi - lo) / 2;
        void *p = malloc(mid);
        if (p) {
            free(p);
            lo = mid;
        } else {
            hi = mid;
        }
    }
    return lo;
}

void mem_init(void) {
    g_total = largest_block();
    g_tier = g_total >= HIGH_TIER_MIN_BYTES ? MEM_TIER_HIGH : MEM_TIER_LOW;
}

MemTier mem_tier(void) { return g_tier; }

size_t mem_largest_free(void) { return largest_block(); }

const char *mem_tier_name(void) { return g_tier == MEM_TIER_HIGH ? "PS2 full" : "PS2 low"; }

size_t mem_heap_total(void) { return g_total; }

size_t mem_heap_used(void) {
    struct mallinfo mi = mallinfo();
    return (size_t)mi.uordblks;
}
