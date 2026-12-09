#pragma once

// The few PSP kernel calls the engine makes, mapped onto the PS2.

#include "psptypes.h"

// The PS2 renderer builds its own packets from the CPU side, so there's no GE cache to flush.
static inline void sceKernelDcacheWritebackAll(void) {}
static inline void sceKernelDcacheWritebackRange(const void *p, unsigned int size) { (void)p; (void)size; }

// Microseconds since boot (ps2/timer.c).
SceInt64 sceKernelGetSystemTimeWide(void);
unsigned int sceKernelGetSystemTimeLow(void);
void sceKernelDelayThread(unsigned int usec);
