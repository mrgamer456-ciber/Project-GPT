#pragma once
#include <stddef.h>
#include <tamtypes.h>
#include <gsKit.h>
#include <gsToolkit.h>
#include <libpad.h>
#define PAD_R1 0x0800
struct PadState { u32 held,pressed; float lx,ly,rx,ry; };
extern GSGLOBAL *gs;
extern GSFONTM *font;
void make_path(char*,size_t,const char*);
bool load_bmp(const char*,GSTEXTURE*);
void game_init();
void game_update(const PadState&);
void game_draw();
