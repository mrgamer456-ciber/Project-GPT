#pragma once

// PSP file calls, served from the game's data archive on the disc (ps2/pakfs.c).
// Paths look like the PSP's: "data/maps/gm_construct.pmap".

#include "psptypes.h"

#define PSP_O_RDONLY 0x0001
#define PSP_SEEK_SET 0
#define PSP_SEEK_CUR 1
#define PSP_SEEK_END 2

typedef struct {
    int st_mode;
    unsigned int st_attr;
    SceOff st_size;
} SceIoStat;

typedef struct {
    SceIoStat d_stat;
    char d_name[256];
    void *d_private;
    int dummy;
} SceIoDirent;

SceUID sceIoOpen(const char *path, int flags, int mode);
int sceIoRead(SceUID fd, void *buf, SceSize size);
SceOff sceIoLseek(SceUID fd, SceOff offset, int whence);
int sceIoClose(SceUID fd);
int sceIoGetstat(const char *path, SceIoStat *st);
SceUID sceIoDopen(const char *path);
int sceIoDread(SceUID d, SceIoDirent *ent);
int sceIoDclose(SceUID d);
