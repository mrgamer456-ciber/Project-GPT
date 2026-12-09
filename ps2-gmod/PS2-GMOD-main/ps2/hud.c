// Debug text overlay. The PSP version rasterised pspDebugScreen's font into a texture; here the
// lines are drawn with the UI's own small font.

#include "hud.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "ui.h"

#define MAX_LINES 32
#define MAX_RECTS 64

typedef struct {
    int x, y;
    unsigned int color;
    char text[72];
} Line;

typedef struct {
    int x, y, w, h;
    unsigned int color;
} Rect;

static Line g_lines[MAX_LINES];
static int g_num_lines;
static Rect g_rects[MAX_RECTS];
static int g_num_rects;

void hud_init(void) {}

void hud_begin(void) {
    g_num_lines = 0;
    g_num_rects = 0;
}

static void add_line(int x, int y, unsigned int abgr, const char *fmt, va_list ap) {
    if (g_num_lines >= MAX_LINES) return;
    Line *l = &g_lines[g_num_lines++];
    vsnprintf(l->text, sizeof(l->text), fmt, ap);
    l->x = x;
    l->y = y;
    l->color = abgr;
}

void hud_print(int col, int row, unsigned int abgr, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    add_line(col * 8, row * 8, abgr, fmt, ap);
    va_end(ap);
}

void hud_print_px(int x, int y, unsigned int abgr, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    add_line(x, y, abgr, fmt, ap);
    va_end(ap);
}

void hud_rect(int x, int y, int w, int h, unsigned int abgr) {
    if (g_num_rects >= MAX_RECTS) return;
    g_rects[g_num_rects++] = (Rect){x, y, w, h, abgr};
}

void hud_draw(void) {
    if (!g_num_lines && !g_num_rects) return;
    ui_begin();
    for (int i = 0; i < g_num_rects; i++) {
        const Rect *r = &g_rects[i];
        ui_rect((float)r->x, (float)r->y, (float)r->w, (float)r->h, r->color);
    }
    for (int i = 0; i < g_num_lines; i++) {
        const Line *l = &g_lines[i];
        ui_text_shadow(FONT_SMALL, (float)l->x, (float)l->y, l->color, ALIGN_LEFT, l->text);
    }
    ui_end();
}
