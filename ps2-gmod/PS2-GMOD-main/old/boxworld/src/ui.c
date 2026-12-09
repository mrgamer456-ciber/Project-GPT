/*
 * Title screen, map picker, options, controls, pause menu and loading screen.
 */
#include <stdio.h>
#include "ui.h"
#include "game.h"
#include "maps.h"

enum { PAGE_NONE, PAGE_MAIN, PAGE_NEWGAME, PAGE_OPTIONS, PAGE_CONTROLS, PAGE_PAUSE };

#define NUM_MAIN    3
#define NUM_PAUSE   6
#define NUM_OPTIONS 7

static const char *main_items[NUM_MAIN] = { "START NEW GAME", "OPTIONS", "CONTROLS" };
static const char *pause_items[NUM_PAUSE] = {
    "RESUME GAME", "CLEAN UP MAP", "CHANGE MAP", "OPTIONS", "CONTROLS", "MAIN MENU"
};
static const char *option_names[NUM_OPTIONS] = {
    "LOOK SENSITIVITY", "INVERT LOOK", "CROSSHAIR", "SHOW HUD", "PHYSGUN COLOUR", "FALL DAMAGE", "GOD MODE"
};
static const char *controls[][2] = {
    { "LEFT STICK", "MOVE" },
    { "RIGHT STICK", "LOOK" },
    { "X", "JUMP / SWIM UP" },
    { "L3", "SPRINT" },
    { "HOLD L1", "SPAWN MENU (R1 CHANGES TAB)" },
    { "R1", "USE TOOL" },
    { "CIRCLE", "TOOL ALT FIRE / FREEZE" },
    { "TRIANGLE", "NEXT TOOL" },
    { "D-PAD UP/DOWN", "PHYSGUN PUSH / PULL" },
    { "SQUARE", "UNDO" },
    { "SELECT", "NOCLIP" },
    { "L2 / R2", "NOCLIP DOWN / UP" },
    { "START", "PAUSE MENU" },
};
#define NUM_CONTROLS ((int)(sizeof(controls) / sizeof(controls[0])))

static const char *tips[] = {
    "TIP: HOLD L1 AND PRESS R1 TO SWITCH SPAWN MENU TABS",
    "TIP: PRESS CIRCLE WHILE HOLDING A PROP TO FREEZE IT",
    "TIP: EXPLOSIVE BARRELS GO OFF IF THEY HIT SOMETHING HARD",
    "TIP: WELD PROPS TOGETHER, THEN ADD BALLOONS",
};

static int page = PAGE_NONE, sel, map_sel = MAP_CONSTRUCT, in_game;
static int stick_x, stick_y, frames;

void ui_open_title(void) { in_game = 0; page = PAGE_MAIN; sel = 0; }
void ui_open_pause(void) { in_game = 1; page = PAGE_PAUSE; sel = 0; }
int  ui_active(void) { return page != PAGE_NONE; }
int  ui_selected_map(void) { return map_sel; }

static void go(int p)
{
    page = p;
    sel = p == PAGE_NEWGAME ? map_sel : 0;
}

static int parent(void) { return in_game ? PAGE_PAUSE : PAGE_MAIN; }
static int wrap(int v, int n) { return (v % n + n) % n; }

/* D-pad presses plus left-stick flicks. */
static void read_nav(const input_t *in, int *dx, int *dy)
{
    int sx = in->lx < -0.6f ? -1 : (in->lx > 0.6f ? 1 : 0);
    int sy = in->ly < -0.6f ? -1 : (in->ly > 0.6f ? 1 : 0);
    *dx = *dy = 0;
    if (in->pressed & PAD_LEFT)  *dx = -1;
    if (in->pressed & PAD_RIGHT) *dx = 1;
    if (in->pressed & PAD_UP)    *dy = -1;
    if (in->pressed & PAD_DOWN)  *dy = 1;
    if (sx && sx != stick_x) *dx = sx;
    if (sy && sy != stick_y) *dy = sy;
    stick_x = sx;
    stick_y = sy;
}

static void change_option(int i, int d)
{
    switch (i) {
    case 0: opts.sensitivity = opts.sensitivity + d < 1 ? 1 : (opts.sensitivity + d > 10 ? 10 : opts.sensitivity + d); break;
    case 1: opts.invert ^= 1; break;
    case 2: opts.crosshair ^= 1; break;
    case 3: opts.hud ^= 1; break;
    case 4: opts.beam = wrap(opts.beam + d, NUM_BEAMS); break;
    case 5: opts.fall_damage ^= 1; break;
    case 6: opts.god ^= 1; break;
    }
}

int ui_update(const input_t *in)
{
    int dx, dy;
    int ok = in->pressed & PAD_CROSS;
    int back = in->pressed & (PAD_CIRCLE | PAD_TRIANGLE);

    frames++;
    read_nav(in, &dx, &dy);

    switch (page) {
    case PAGE_MAIN:
        sel = wrap(sel + dy, NUM_MAIN);
        if (ok)
            go(sel == 0 ? PAGE_NEWGAME : (sel == 1 ? PAGE_OPTIONS : PAGE_CONTROLS));
        break;

    case PAGE_PAUSE:
        if ((in->pressed & PAD_START) || back) {
            page = PAGE_NONE;
            return UI_RESUME;
        }
        sel = wrap(sel + dy, NUM_PAUSE);
        if (ok) {
            switch (sel) {
            case 0: page = PAGE_NONE; return UI_RESUME;
            case 1: page = PAGE_NONE; return UI_CLEANUP;
            case 2: go(PAGE_NEWGAME); break;
            case 3: go(PAGE_OPTIONS); break;
            case 4: go(PAGE_CONTROLS); break;
            case 5: page = PAGE_NONE; return UI_MAIN_MENU;
            }
        }
        break;

    case PAGE_NEWGAME: {
        int col = sel % 2, row = sel / 2;
        if (dx) col = wrap(col + dx, 2);
        if (dy) row = wrap(row + dy, 2);
        sel = map_sel = row * 2 + col;
        if (ok) {
            page = PAGE_NONE;
            return UI_START_MAP;
        }
        if (back)
            go(parent());
        break;
    }

    case PAGE_OPTIONS:
        sel = wrap(sel + dy, NUM_OPTIONS);
        if (dx || ok)
            change_option(sel, dx ? dx : 1);
        if (back)
            go(parent());
        break;

    case PAGE_CONTROLS:
        if (back || ok)
            go(parent());
        break;
    }
    return UI_NONE;
}

/* ----------------------------------------------------------- drawing -- */

#define WHITE gfx_rgba(255, 255, 255, 0x80)

static void footer(const char *hint)
{
    gfx_text(16, 428, 1, "PS2MOD V0.2", gfx_rgba(150, 150, 150, 0x80));
    gfx_text(624 - gfx_text_width(hint, 1), 428, 1, hint, gfx_rgba(200, 200, 200, 0x80));
}

static void header(const char *title)
{
    gfx_rect(0, 0, 640, 448, gfx_rgba(10, 12, 16, 0x60));
    gfx_rect(0, 0, 640, 44, gfx_rgba(30, 60, 110, 0x78));
    gfx_text_shadow(24, 14, 2, title, WHITE);
}

/* GMod-style menu: list on a dark gradient down the left side. */
static void side_menu(const char *subtitle, const char **items, int n)
{
    int i;
    u64 dark = gfx_rgba(0, 0, 0, 0x70), clear = gfx_rgba(0, 0, 0, 0x00);

    gfx_tri(0, 0, 320, 0, 320, 448, dark, clear, clear);
    gfx_tri(0, 0, 320, 448, 0, 448, dark, clear, dark);

    gfx_text_shadow(36, 50, 6, "PS2MOD", WHITE);
    gfx_text(40, 104, 1, subtitle, gfx_rgba(120, 180, 255, 0x80));

    for (i = 0; i < n; i++) {
        float y = 160 + i * 32;
        int s = i == sel;
        if (s) {
            gfx_rect(30, y - 8, 300, y + 22, gfx_rgba(255, 255, 255, 0x18));
            gfx_rect(30, y - 8, 34, y + 22, gfx_rgba(60, 140, 230, 0x80));
        }
        gfx_text_shadow(44, y, 2, items[i], s ? WHITE : gfx_rgba(185, 185, 185, 0x80));
    }
    footer("UP/DOWN: CHOOSE   X: SELECT   O: BACK");
}

static void draw_thumb(float x, float y, float w, float h, const map_t *m)
{
    float hy = y + h * 0.62f;
    int i;
    u64 top = gfx_rgb(m->zenith, 0x80), sky = gfx_rgb(m->thumb_sky, 0x80);

    gfx_tri(x, y, x + w, y, x + w, hy, top, top, sky);
    gfx_tri(x, y, x + w, hy, x, hy, top, sky, sky);
    gfx_rect(x, hy, x + w, y + h, gfx_rgb(m->thumb_ground, 0x80));
    for (i = 0; i < 3; i++) {
        const thumb_rect_t *r = &m->thumb[i];
        float bottom = hy - r->y * h;
        if (r->w <= 0.0f)
            continue;
        gfx_rect(x + r->x * w, bottom - r->h * h, x + (r->x + r->w) * w, bottom, gfx_rgb(r->c, 0x80));
    }
}

static void draw_newgame(void)
{
    const map_t *m = &maps[map_sel];
    int i;

    header("START NEW GAME");
    for (i = 0; i < NUM_MAPS; i++) {
        float x = 40 + (i % 2) * 175, y = 64 + (i / 2) * 170;
        int s = i == map_sel;
        gfx_rect(x - 6, y - 6, x + 166, y + 134, s ? gfx_rgba(60, 70, 90, 0x80) : gfx_rgba(35, 37, 42, 0x80));
        draw_thumb(x, y, 160, 104, &maps[i]);
        if (s)
            gfx_frame(x - 6, y - 6, x + 166, y + 134, 3, gfx_rgba(90, 170, 255, 0x80));
        gfx_text_shadow(x + 80 - gfx_text_width(maps[i].name, 1) / 2, y + 114, 1, maps[i].name, WHITE);
    }

    gfx_rect(400, 58, 616, 404, gfx_rgba(25, 27, 32, 0x78));
    gfx_text_shadow(412, 72, 2, m->name, WHITE);
    gfx_text(412, 100, 1, m->desc, gfx_rgba(200, 200, 200, 0x80));
    gfx_text(412, 150, 1, "GAMEMODE:  SANDBOX", gfx_rgba(170, 170, 170, 0x80));
    gfx_text(412, 166, 1, "MAX PROPS: 64", gfx_rgba(170, 170, 170, 0x80));
    gfx_text(412, 182, 1, "PLAYERS:   1", gfx_rgba(170, 170, 170, 0x80));
    gfx_rect(412, 352, 604, 390, (frames / 20) & 1 ? gfx_rgba(50, 120, 210, 0x80) : gfx_rgba(60, 140, 230, 0x80));
    gfx_text_shadow(508 - gfx_text_width("START GAME", 2) / 2, 364, 2, "START GAME", WHITE);
    footer("D-PAD: CHOOSE MAP   X: START   O: BACK");
}

static void draw_options(void)
{
    int i;
    char buf[24];

    header("OPTIONS");
    for (i = 0; i < NUM_OPTIONS; i++) {
        float y = 76 + i * 40;
        int s = i == sel;
        u64 on = gfx_rgba(110, 220, 110, 0x80), off = gfx_rgba(220, 110, 100, 0x80);
        int v = 0;

        gfx_rect(70, y - 10, 570, y + 22, s ? gfx_rgba(60, 70, 90, 0x80) : gfx_rgba(30, 32, 38, 0x70));
        if (s)
            gfx_rect(70, y - 10, 74, y + 22, gfx_rgba(60, 140, 230, 0x80));
        gfx_text(90, y, 1, option_names[i], WHITE);

        switch (i) {
        case 0: {
            int k;
            for (k = 0; k < 10; k++)
                gfx_rect(360 + k * 18, y - 2, 374 + k * 18, y + 12,
                         k < opts.sensitivity ? gfx_rgba(60, 140, 230, 0x80) : gfx_rgba(70, 72, 80, 0x80));
            continue;
        }
        case 4: {
            rgb c = game_beam_colour(opts.beam);
            gfx_rect(360, y - 2, 380, y + 12, gfx_rgb(c, 0x80));
            snprintf(buf, sizeof(buf), "< %s >", game_beam_name(opts.beam));
            gfx_text(392, y + 1, 1, buf, WHITE);
            continue;
        }
        case 1: v = opts.invert; break;
        case 2: v = opts.crosshair; break;
        case 3: v = opts.hud; break;
        case 5: v = opts.fall_damage; break;
        case 6: v = opts.god; break;
        }
        gfx_text(360, y + 1, 1, v ? "ON" : "OFF", v ? on : off);
    }
    footer("UP/DOWN: CHOOSE   LEFT/RIGHT: CHANGE   O: BACK");
}

static void draw_controls(void)
{
    int i;
    header("CONTROLS");
    for (i = 0; i < NUM_CONTROLS; i++) {
        float y = 64 + i * 26;
        gfx_rect(80, y - 6, 560, y + 14, gfx_rgba(30, 32, 38, 0x60));
        gfx_text(96, y, 1, controls[i][0], gfx_rgba(255, 220, 40, 0x80));
        gfx_text(260, y, 1, controls[i][1], WHITE);
    }
    footer("O: BACK");
}

void ui_draw(void)
{
    switch (page) {
    case PAGE_MAIN:     side_menu("A SANDBOX FOR THE PLAYSTATION 2", main_items, NUM_MAIN); break;
    case PAGE_PAUSE:
        gfx_rect(0, 0, 640, 448, gfx_rgba(0, 0, 0, 0x30));
        side_menu("PAUSED", pause_items, NUM_PAUSE);
        break;
    case PAGE_NEWGAME:  draw_newgame(); break;
    case PAGE_OPTIONS:  draw_options(); break;
    case PAGE_CONTROLS: draw_controls(); break;
    }
}

void ui_draw_loading(int map, float progress)
{
    static const char *steps[] = {
        "RETRIEVING SERVER INFO...", "SENDING CLIENT INFO...", "STARTING LUA...", "SPAWNING PROPS...",
    };
    const map_t *m = &maps[map];
    int step = (int)(progress * 4.0f);
    u64 top = gfx_rgba(20, 24, 34, 0x80), bottom = gfx_rgba(4, 4, 6, 0x80);

    if (step > 3) step = 3;
    if (progress > 1.0f) progress = 1.0f;

    gfx_tri(0, 0, 640, 0, 640, 448, top, top, bottom);
    gfx_tri(0, 0, 640, 448, 0, 448, top, bottom, bottom);

    draw_thumb(240, 70, 160, 104, m);
    gfx_frame(238, 68, 402, 176, 2, gfx_rgba(90, 90, 100, 0x80));
    gfx_text_shadow(320 - gfx_text_width(m->name, 3) / 2, 200, 3, m->name, WHITE);
    gfx_text(320 - gfx_text_width("SANDBOX", 1) / 2, 230, 1, "SANDBOX", gfx_rgba(120, 180, 255, 0x80));

    gfx_rect(140, 268, 500, 282, gfx_rgba(40, 42, 50, 0x80));
    gfx_rect(142, 270, 142 + 356 * progress, 280, gfx_rgba(60, 140, 230, 0x80));
    gfx_text(320 - gfx_text_width(steps[step], 1) / 2, 292, 1, steps[step], gfx_rgba(200, 200, 200, 0x80));

    gfx_text(320 - gfx_text_width(tips[map % 4], 1) / 2, 400, 1, tips[map % 4], gfx_rgba(150, 150, 160, 0x80));
}
