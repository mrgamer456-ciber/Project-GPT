// PS2 entry point: brings up the IOP modules (controller, sound), the GS, the disc archive,
// then runs the engine's menu/game loop exactly like the PSP build's main.c.

#include <iopcontrol.h>
#include <kernel.h>
#include <loadfile.h>
#include <sbv_patches.h>
#include <sifrpc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "audio.h"
#include "game.h"
#include "gfx.h"
#include "hud.h"
#include "input.h"
#include "map.h"
#include "mem.h"
#include "menu.h"
#include "net.h"
#include "pak.h"
#include "pspkernel.h"
#include "settings.h"
#include "ui.h"

extern unsigned char audsrv_irx[], ps2dev9_irx[], netman_irx[], smap_irx[];
extern unsigned int size_audsrv_irx, size_ps2dev9_irx, size_netman_irx, size_smap_irx;
extern int g_net_hw; // net.c

// Loads an embedded IOP driver; 1 if it started and stayed resident.
static int load_irx(void *irx, unsigned int size) {
    int ret = 0;
    int id = SifExecModuleBuffer(irx, size, 0, NULL, &ret);
    return id >= 0 && ret != 1; // 1 = NO_RESIDENT_END: the driver gave up (no hardware)
}

// Lets lower-priority system threads (the TCP/IP stack) run: the game loop never blocks otherwise.
static void alarm_wakeup(s32 id, u16 time, void *arg) {
    (void)id;
    (void)time;
    iWakeupThread(*(int *)arg);
}
static void yield_ms(int ms) {
    int tid = GetThreadId();
    SetAlarm((u16)(ms * 16), alarm_wakeup, &tid);
    SleepThread();
}

int pakfs_init(char *where, int where_len);
extern float g_ps2_prof[4];

static int g_ignore_input; // "lockinput" in data/autoload.txt, for unattended test runs

static void start_iop(void) {
    SifInitRpc(0);
    while (!SifIopReset("", 0)) {
    }
    while (!SifIopSync()) {
    }
    SifInitRpc(0);
    sbv_patch_enable_lmb();
    sbv_patch_disable_prefix_check();
    SifLoadModule("rom0:SIO2MAN", 0, NULL);
    SifLoadModule("rom0:PADMAN", 0, NULL);
    SifLoadModule("rom0:LIBSD", 0, NULL);
    load_irx(audsrv_irx, size_audsrv_irx);
    // Network adapter: dev9 gives up on a PS2 without one, which just leaves multiplayer off
    g_net_hw = load_irx(ps2dev9_irx, size_ps2dev9_irx) && load_irx(netman_irx, size_netman_irx) &&
               load_irx(smap_irx, size_smap_irx);
}

// Nothing else can be shown without ui.pak, so a missing archive gets a plain coloured screen.
static void fatal_screen(unsigned int abgr) {
    for (;;) {
        gfx_begin_frame(abgr);
        gfx_end_frame();
        gfx_present(1);
    }
}

// The blue loading screen, shown at boot and while a map (or the menu's background map) loads.
// name is the map being loaded, or NULL for the title screen.
#define LOADING_BLUE 0xFF8A3A12 // ABGR
static void draw_loading(const char *name) {
    gfx_begin_frame(LOADING_BLUE);
    if (ui_ready()) {
        ui_begin();
        ui_rect(0, 0, 480, 136, 0x30FFFFFF); // lighter top half, a cheap gradient
        ui_rect(0, 236, 480, 36, 0x40000000);
        if (name) {
            if (ui_map_thumb(name, 240 - 64, 56, 128, 128)) ui_outline(240 - 65, 55, 130, 130, 0x80FFFFFF);
            ui_text_shadow(FONT_LARGE, 240, 196, 0xFFFFFFFF, ALIGN_CENTER, name);
        } else {
            ui_text_shadow(FONT_TITLE, 240, 100, 0xFFFFFFFF, ALIGN_CENTER, "PS2GMOD");
            ui_text_shadow(FONT_SMALL, 240, 150, 0xFFE0E0E0, ALIGN_CENTER, "by Retcon");
        }
        ui_text_shadow(FONT_SMALL, 240, 246, 0xFFFFFFFF, ALIGN_CENTER, "Loading...");
        ui_end();
    }
    gfx_end_frame();
    gfx_present(1);
}

static void open_menu(void) {
    draw_loading(NULL); // menu_open loads the background map
    menu_open();
}

static int start_game(const char *name, char *status, int status_len) {
    menu_close();
    draw_loading(name);
    if (game_start(name, status, status_len) == 0) return 1;
    open_menu();
    return 0;
}

// Dev shortcut, as on the PSP: data/autoload.txt's first line is "mapname [x y z yaw pitch]",
// later lines are game_command() lines. It lets a test run skip the menus.
static int run_autoload(char *status, int status_len) {
    unsigned int size;
    char *text = pak_read_file("data/autoload.txt", &size);
    if (!text) return 0;
    int started = 0, first = 1;
    char *p = text, *end = text + size;
    while (p < end) {
        char line[128];
        int n = 0;
        while (p < end && *p != '\n' && n < (int)sizeof(line) - 1) line[n++] = *p++;
        line[n] = 0;
        while (p < end && *p != '\n') p++;
        p++;
        if (first) {
            first = 0;
            char nm[32];
            float c[5];
            int k = sscanf(line, "%31s %f %f %f %f %f", nm, &c[0], &c[1], &c[2], &c[3], &c[4]);
            if (k >= 1 && strcmp(nm, "menu") != 0 && start_game(nm, status, status_len)) {
                started = 1;
                if (k == 6) game_set_view(c[0], c[1], c[2], c[3], c[4]);
            }
        } else if (strncmp(line, "lockinput", 9) == 0) {
            g_ignore_input = 1;
        } else if (started && line[0]) {
            game_command(line);
        }
    }
    free(text);
    return started;
}

int main(int argc, char *argv[]) {
    (void)argc;
    (void)argv;
    start_iop();
    ChangeThreadPriority(GetThreadId(), 40); // the sound mixer thread runs above this

    gfx_init();
    draw_loading(NULL); // plain blue until ui.pak is in
    char where[64];
    if (pakfs_init(where, sizeof(where)) < 0) fatal_screen(0xFF000080); // dark red: no DATA.PAK

    mem_init();
    input_init();
    hud_init();
    settings_load();
    if (ui_load() < 0) fatal_screen(0xFF800080); // purple: DATA.PAK has no ui.pak
    draw_loading(NULL);
    audio_init();

    // Props and NPCs load now, before the menu's background map, so they sit at the bottom of the
    // heap for good and every map gets one unbroken block above them
    game_preload();

    char status[96] = "";
    open_menu();
    int in_game = run_autoload(status, sizeof(status));
    if (status[0]) menu_set_error(status);

    InputState in;
    SceInt64 t_prev = sceKernelGetSystemTimeWide();
    // FPS: a smoothed frame time, so the number settles quickly and isn't dragged down by map loads
    SceInt64 t_shown = t_prev;
    float frame_avg = 1.0f / 60.0f;
    float fps = 60.0f;

    for (;;) {
        SceInt64 now = sceKernelGetSystemTimeWide();
        float dt = (float)(now - t_prev) / 1000000.0f;
        if (dt > 0.0f && dt < 0.5f) frame_avg += (dt - frame_avg) * 0.1f; // a loading stall isn't a frame
        if (now - t_shown >= 250000) {
            fps = 1.0f / frame_avg;
            t_shown = now;
        }
        if (dt > 0.1f) dt = 0.1f;
        t_prev = now;
        input_update(&in);
        if (g_ignore_input) memset(&in, 0, sizeof(in));
        gu_vu1(g_settings.vu1); // Options > VU1 renderer

        if (in_game) {
            SceInt64 tu = sceKernelGetSystemTimeWide();
            GameResult r = game_update(&in, dt);
            g_ps2_prof[3] = (float)(sceKernelGetSystemTimeWide() - tu) / 1000.0f;
            if (r == GAME_QUIT) {
                game_end();
                in_game = 0;
                open_menu();
            } else if (r == GAME_EXIT_TO_MENU) {
                char why[64];
                snprintf(why, sizeof(why), "%s", game_exit_message());
                game_end();
                in_game = 0;
                open_menu();
                if (why[0]) menu_set_error(why);
            } else {
                game_render(fps);
            }
        } else {
            char map[32];
            MenuResult r = menu_update(&in, dt, map, sizeof(map));
            if (r == MENU_START_GAME || r == MENU_HOST_GAME || r == MENU_JOIN_GAME) {
                int slot = 0;
                unsigned char host_mac[6];
                if (r == MENU_JOIN_GAME) menu_join_info(&slot, host_mac);
                if (start_game(map, status, sizeof(status))) {
                    in_game = 1;
                    if (r == MENU_HOST_GAME) game_host();
                    if (r == MENU_JOIN_GAME) game_join(slot, host_mac);
                } else {
                    if (r == MENU_JOIN_GAME) {
                        net_stop(); // we don't have the host's map
                        snprintf(status, sizeof(status), "Can't join: you don't have the map %s", map);
                    }
                    menu_set_error(status);
                }
                t_prev = sceKernelGetSystemTimeWide();
                continue;
            }
            menu_render(fps);
        }

        if (net_active() || net_poll() == NET_CONNECTING) yield_ms(1);
    }
    return 0;
}
