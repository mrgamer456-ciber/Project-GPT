// The PSP's sceIo file calls, served from one archive on the disc (DATA.PAK).
//
// ISO9660 on the PS2 only allows short upper-case 8.3 names, but the engine's data has names like
// "data/maps/gm_construct.low.pmap". tools/mkpak.py packs the whole data folder into one file with
// a directory of full paths, and this file looks paths up in it.
//
// Layout: 16-byte header ("P2PK", count, 0, 0), then count 64-byte entries
// (52-byte path, u32 offset, u32 size, u32 0), then the files, each 2048-byte aligned.

#include <ctype.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "pspiofilemgr.h"

typedef struct {
    char path[52];
    unsigned int offset, size, reserved;
} PakEntry;

#define MAX_OPEN 8
#define MAX_DIRS 4

#define MAX_PARTS 8 // DATA.PAK, DATA1.PAK...: each under 2GB, since seeks are 32-bit

static int g_fd = -1;
static int g_part_fd[MAX_PARTS];
static PakEntry *g_dir; // every part's entries; 'reserved' holds the part
static int g_count;

static struct {
    int entry;
    SceOff pos;
    int used;
} g_open[MAX_OPEN];

static struct {
    char prefix[64];
    int next;
    int used;
} g_dirs[MAX_DIRS];

static const char *k_archives[] = {"cdrom0:\\DATA.PAK;1", "host:DATA.PAK", "host:build/DATA.PAK", "mass:/PS2MOD/DATA.PAK"};

int pakfs_init(char *where, int where_len) {
    for (unsigned i = 0; i < sizeof(k_archives) / sizeof(k_archives[0]); i++) {
        int fd = open(k_archives[i], O_RDONLY);
        if (fd < 0) continue;
        unsigned int hdr[4];
        if (read(fd, hdr, 16) != 16 || memcmp(hdr, "P2PK", 4) != 0) {
            close(fd);
            continue;
        }
        g_count = (int)hdr[1];
        g_dir = malloc(sizeof(PakEntry) * (size_t)g_count);
        if (!g_dir || read(fd, g_dir, sizeof(PakEntry) * g_count) != (int)(sizeof(PakEntry) * g_count)) {
            free(g_dir);
            g_dir = NULL;
            close(fd);
            continue;
        }
        g_fd = fd;
        g_part_fd[0] = fd;
        for (int e = 0; e < g_count; e++) g_dir[e].reserved = 0;
        // Further parts sit next to it: "...DATA.PAK" -> "...DATA1.PAK"
        const char *base = k_archives[i];
        const char *dot = strstr(base, "DATA.PAK");
        for (int part = 1; dot && part < MAX_PARTS; part++) {
            char path[64];
            snprintf(path, sizeof(path), "%.*sDATA%d.PAK%s", (int)(dot - base), base, part, dot + 8);
            int pf = open(path, O_RDONLY);
            if (pf < 0) break;
            unsigned int ph[4];
            PakEntry *grown = NULL;
            if (read(pf, ph, 16) == 16 && memcmp(ph, "P2PK", 4) == 0) {
                grown = realloc(g_dir, sizeof(PakEntry) * (size_t)(g_count + (int)ph[1]));
            }
            if (!grown || read(pf, grown + g_count, sizeof(PakEntry) * ph[1]) != (int)(sizeof(PakEntry) * ph[1])) {
                if (grown) g_dir = grown;
                close(pf);
                break;
            }
            g_dir = grown;
            for (unsigned e = 0; e < ph[1]; e++) g_dir[g_count + (int)e].reserved = (unsigned)part;
            g_count += (int)ph[1];
            g_part_fd[part] = pf;
        }
        if (where) snprintf(where, where_len, "%s", k_archives[i]);
        return 0;
    }
    return -1;
}

// "./data//maps/X.pmap" -> "data/maps/x.pmap"
static void normalize(const char *in, char *out, int max) {
    int n = 0;
    while (in[0] == '.' && in[1] == '/') in += 2;
    while (*in == '/') in++;
    for (; *in && n < max - 1; in++) {
        char c = *in == '\\' ? '/' : *in;
        if (c == '/' && n > 0 && out[n - 1] == '/') continue;
        out[n++] = (char)tolower((unsigned char)c);
    }
    while (n > 0 && out[n - 1] == '/') n--;
    out[n] = 0;
}

static int find(const char *path) {
    char p[64];
    normalize(path, p, sizeof(p));
    for (int i = 0; i < g_count; i++) {
        if (strcmp(g_dir[i].path, p) == 0) return i;
    }
    return -1;
}

SceUID sceIoOpen(const char *path, int flags, int mode) {
    (void)mode;
    if (g_fd < 0 || (flags & ~PSP_O_RDONLY)) return -1;
    int e = find(path);
    if (e < 0) return -1;
    for (int i = 0; i < MAX_OPEN; i++) {
        if (!g_open[i].used) {
            g_open[i].used = 1;
            g_open[i].entry = e;
            g_open[i].pos = 0;
            return i;
        }
    }
    return -1;
}

int sceIoRead(SceUID fd, void *buf, SceSize size) {
    if (fd < 0 || fd >= MAX_OPEN || !g_open[fd].used) return -1;
    const PakEntry *e = &g_dir[g_open[fd].entry];
    SceOff left = (SceOff)e->size - g_open[fd].pos;
    if (left <= 0) return 0;
    if ((SceOff)size > left) size = (SceSize)left;
    int pfd = g_part_fd[e->reserved < MAX_PARTS ? e->reserved : 0];
    if (lseek(pfd, (off_t)(e->offset + g_open[fd].pos), SEEK_SET) < 0) return -1;
    int got = read(pfd, buf, size);
    if (got > 0) g_open[fd].pos += got;
    return got;
}

SceOff sceIoLseek(SceUID fd, SceOff offset, int whence) {
    if (fd < 0 || fd >= MAX_OPEN || !g_open[fd].used) return -1;
    SceOff size = g_dir[g_open[fd].entry].size;
    SceOff pos = whence == PSP_SEEK_SET ? offset : whence == PSP_SEEK_CUR ? g_open[fd].pos + offset : size + offset;
    if (pos < 0) pos = 0;
    if (pos > size) pos = size;
    g_open[fd].pos = pos;
    return pos;
}

int sceIoClose(SceUID fd) {
    if (fd < 0 || fd >= MAX_OPEN) return -1;
    g_open[fd].used = 0;
    return 0;
}

int sceIoGetstat(const char *path, SceIoStat *st) {
    int e = find(path);
    if (e < 0) return -1;
    if (st) {
        memset(st, 0, sizeof(*st));
        st->st_size = g_dir[e].size;
    }
    return 0;
}

SceUID sceIoDopen(const char *path) {
    if (g_fd < 0) return -1;
    for (int i = 0; i < MAX_DIRS; i++) {
        if (!g_dirs[i].used) {
            normalize(path, g_dirs[i].prefix, sizeof(g_dirs[i].prefix) - 1);
            strcat(g_dirs[i].prefix, "/");
            g_dirs[i].next = 0;
            g_dirs[i].used = 1;
            return i;
        }
    }
    return -1;
}

int sceIoDread(SceUID d, SceIoDirent *ent) {
    if (d < 0 || d >= MAX_DIRS || !g_dirs[d].used) return -1;
    size_t plen = strlen(g_dirs[d].prefix);
    while (g_dirs[d].next < g_count) {
        const PakEntry *e = &g_dir[g_dirs[d].next++];
        if (strncmp(e->path, g_dirs[d].prefix, plen) != 0) continue;
        const char *rest = e->path + plen;
        if (strchr(rest, '/')) continue; // in a subfolder
        memset(ent, 0, sizeof(*ent));
        snprintf(ent->d_name, sizeof(ent->d_name), "%s", rest);
        ent->d_stat.st_size = e->size;
        return 1;
    }
    return 0;
}

int sceIoDclose(SceUID d) {
    if (d < 0 || d >= MAX_DIRS) return -1;
    g_dirs[d].used = 0;
    return 0;
}
