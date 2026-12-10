// common.h - interface compartilhada do menu e do jogo Backrooms PS2
#pragma once
#include <stddef.h>
#include <tamtypes.h>
#include <gsKit.h>
#include <gsToolkit.h>
struct PadState { u32 held; u32 pressed; float lx, ly, rx, ry; };
extern GSGLOBAL *gs;
extern GSFONTM *font;
u64 rgba(int r, int g, int b, int a = 0x80);
void make_path(char *out, size_t n, const char *rel);
bool load_bmp(const char *path, GSTEXTURE *tex);
void draw_text_center(float cy, float scale, u64 color, const char *txt);
void draw_text_left(float x, float y, float scale, u64 color, const char *txt);
void game_load_begin();
bool game_load_step();
float game_load_progress();
const char *game_load_status();
bool game_init();
void game_start();
bool game_update(const PadState &pad);
void game_draw(int frame);
