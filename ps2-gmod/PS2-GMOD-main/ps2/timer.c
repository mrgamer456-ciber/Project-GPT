#include <kernel.h>
#include <timer.h>

#include "pspkernel.h"

SceInt64 sceKernelGetSystemTimeWide(void) {
    return (SceInt64)(GetTimerSystemTime() * 1000000ull / kBUSCLK);
}

unsigned int sceKernelGetSystemTimeLow(void) {
    return (unsigned int)sceKernelGetSystemTimeWide();
}

void sceKernelDelayThread(unsigned int usec) {
    SceInt64 end = sceKernelGetSystemTimeWide() + usec;
    while (sceKernelGetSystemTimeWide() < end) {
    }
}
