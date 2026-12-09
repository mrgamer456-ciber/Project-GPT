// The engine's sound mixer (same voices and 3D panning as the PSP version), feeding audsrv.
// A mixer thread at a higher priority than the game blocks in audsrv_wait_audio until the IOP's
// buffer has room, mixes a block and queues it.

#include <audsrv.h>
#include <kernel.h>
#include <stdlib.h>
#include <string.h>

#include "audio.h"
#include "mem.h"
#include "pak.h"
#include "pmap_format.h"

#define OUT_RATE 22050
#define BLOCK 512 // stereo frames per block
#define MAX_VOICES 16
#define HEAR_DIST 1800.0f

typedef struct {
    char name[24];
    uint32_t first;
    uint32_t count;
    uint32_t loop;
} SndEntry;

typedef struct {
    const short *data;
    uint32_t len;
    uint32_t pos;  // 16.16 fixed point
    uint32_t step; // 16.16
    int vol_l, vol_r;
    int loop;
    int active;
    int serial;
} Voice;

static void *g_file;
static const SndEntry *g_sounds;
static int g_num_sounds;
static const short *g_pcm;
static uint32_t g_rate = 22050;

static Voice g_voices[MAX_VOICES];
static int g_serial = 1;
static int g_sema = -1;
static int g_thread = -1;
static volatile int g_run;
static int g_ok;
static short __attribute__((aligned(64))) g_out[BLOCK * 2];
static unsigned char __attribute__((aligned(16))) g_stack[16 * 1024];

static vec3 g_listener;
static float g_listener_yaw;

extern void *_gp;

static void mixer_thread(void *arg) {
    (void)arg;
    static int mix[BLOCK * 2];
    while (g_run) {
        audsrv_wait_audio(sizeof(g_out));
        memset(mix, 0, sizeof(mix));
        WaitSema(g_sema);
        for (int v = 0; v < MAX_VOICES; v++) {
            Voice *vc = &g_voices[v];
            if (!vc->active) continue;
            uint32_t end = vc->len << 16;
            for (int i = 0; i < BLOCK; i++) {
                if (vc->pos >= end) {
                    if (vc->loop) {
                        vc->pos -= end;
                    } else {
                        vc->active = 0;
                        break;
                    }
                }
                int s = vc->data[vc->pos >> 16];
                mix[i * 2] += (s * vc->vol_l) >> 8;
                mix[i * 2 + 1] += (s * vc->vol_r) >> 8;
                vc->pos += vc->step;
            }
        }
        SignalSema(g_sema);
        for (int i = 0; i < BLOCK * 2; i++) {
            int s = mix[i];
            g_out[i] = (short)(s > 32767 ? 32767 : (s < -32768 ? -32768 : s));
        }
        audsrv_play_audio((char *)g_out, sizeof(g_out));
    }
    ExitDeleteThread();
}

int audio_init(void) {
    // The 16 kHz pack: the 44.1 kHz one costs 3.5 MB more of the 32 MB, which the maps need more
    const char *path = "data/sounds.low.psnd";
    if (!pak_file_exists(path)) path = "data/sounds.psnd";
    unsigned int size;
    g_file = pak_read_file(path, &size);
    if (!g_file) return -1;
    const PmapHeader *h = g_file;
    if (memcmp(h->magic, "PSND", 4) != 0) {
        free(g_file);
        g_file = NULL;
        return -2;
    }
    const PmapSection *s = pak_find(g_file, PMAP_SECTION_ID('S', 'N', 'D', 'S'));
    const PmapSection *p = pak_find(g_file, PMAP_SECTION_ID('P', 'C', 'M', ' '));
    const PmapSection *r = pak_find(g_file, PMAP_SECTION_ID('R', 'A', 'T', 'E'));
    if (!s || !p) return -3;
    g_sounds = (const SndEntry *)((const char *)g_file + s->offset);
    g_num_sounds = (int)s->count;
    g_pcm = (const short *)((const char *)g_file + p->offset);
    if (r) g_rate = *(const uint32_t *)((const char *)g_file + r->offset);

    if (audsrv_init() != 0) return -4;
    struct audsrv_fmt_t fmt = {OUT_RATE, 16, 2};
    if (audsrv_set_format(&fmt) != 0) return -5;
    audsrv_set_volume(MAX_VOLUME);

    ee_sema_t sema;
    memset(&sema, 0, sizeof(sema));
    sema.init_count = 1;
    sema.max_count = 1;
    g_sema = CreateSema(&sema);
    if (g_sema < 0) return -6;

    ee_thread_t th;
    memset(&th, 0, sizeof(th));
    th.func = mixer_thread;
    th.stack = g_stack;
    th.stack_size = sizeof(g_stack);
    th.gp_reg = &_gp;
    th.initial_priority = 30; // above the game's main thread (see main.c)
    g_thread = CreateThread(&th);
    if (g_thread < 0) return -7;
    g_run = 1;
    StartThread(g_thread, NULL);
    g_ok = 1;
    return 0;
}

void audio_shutdown(void) {
    g_run = 0;
}

int snd_find(const char *name) {
    for (int i = 0; i < g_num_sounds; i++) {
        if (strncmp(g_sounds[i].name, name, sizeof(g_sounds[i].name)) == 0) return i;
    }
    return -1;
}

static int start_voice(int id, float vol, float pan, int loop) {
    if (id < 0 || id >= g_num_sounds || !g_ok || vol <= 0.01f) return -1;
    int n = 1;
    while (id + n < g_num_sounds && strcmp(g_sounds[id + n].name, g_sounds[id].name) == 0) n++;
    const SndEntry *e = &g_sounds[id + (n > 1 ? rand() % n : 0)];

    if (vol > 1.0f) vol = 1.0f;
    if (pan < -1.0f) pan = -1.0f;
    if (pan > 1.0f) pan = 1.0f;
    WaitSema(g_sema);
    int best = 0, best_vol = 1 << 30;
    for (int i = 0; i < MAX_VOICES; i++) {
        if (!g_voices[i].active) {
            best = i;
            break;
        }
        int v = g_voices[i].vol_l + g_voices[i].vol_r;
        if (!g_voices[i].loop && v < best_vol) {
            best_vol = v;
            best = i;
        }
    }
    Voice *vc = &g_voices[best];
    vc->data = g_pcm + e->first;
    vc->len = e->count;
    vc->pos = 0;
    // Bits 8-11 of the flags: the sound is stored at the pack's rate divided by 2^that (voices)
    vc->step = (uint32_t)(((uint64_t)(g_rate >> ((e->loop >> 8) & 15)) << 16) / OUT_RATE);
    vc->vol_l = (int)(vol * 256.0f * (pan > 0.0f ? 1.0f - pan * 0.8f : 1.0f));
    vc->vol_r = (int)(vol * 256.0f * (pan < 0.0f ? 1.0f + pan * 0.8f : 1.0f));
    vc->loop = loop || (e->loop & 1);
    vc->serial = g_serial++;
    vc->active = 1;
    int handle = best | (vc->serial << 8);
    SignalSema(g_sema);
    return handle;
}

int snd_play(int id, float vol, float pan) { return start_voice(id, vol, pan, 0); }

int snd_loop(int id, float vol) { return start_voice(id, vol, 0.0f, 1); }

void snd_stop(int handle) {
    if (handle < 0 || !g_ok) return;
    int v = handle & 0xFF;
    if (v >= MAX_VOICES) return;
    WaitSema(g_sema);
    if (g_voices[v].active && g_voices[v].serial == (handle >> 8)) g_voices[v].active = 0;
    SignalSema(g_sema);
}

void snd_set_listener(vec3 pos, float yaw_deg) {
    g_listener = pos;
    g_listener_yaw = yaw_deg;
}

int snd_play_at(int id, vec3 pos, float vol) {
    vec3 d = v3_sub(pos, g_listener);
    float dist = v3_len(d);
    float att = 1.0f - dist / HEAR_DIST;
    if (att <= 0.0f) return -1;
    float yaw = g_listener_yaw * (3.14159265f / 180.0f);
    vec3 right = v3(sinf(yaw), -cosf(yaw), 0.0f);
    float pan = dist > 1.0f ? v3_dot(d, right) / dist : 0.0f;
    return start_voice(id, vol * att * att, pan, 0);
}
