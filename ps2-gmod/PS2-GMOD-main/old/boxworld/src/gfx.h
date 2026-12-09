#ifndef GFX_H
#define GFX_H

#include <tamtypes.h>
#include "vec.h"

typedef struct { float r, g, b; } rgb;

/* HUD drawing uses a virtual 640x448 canvas, scaled to the real framebuffer. */
#define HUD_W 640.0f
#define HUD_H 448.0f

void  gfx_init(void);
float gfx_frame_dt(void);
void  gfx_set_atmosphere(rgb zenith, rgb fog, float fog_start, float fog_end);
float gfx_fog_end(void);
void  gfx_begin_frame(vec3 eye, float yaw, float pitch);
void  gfx_begin_2d(void);
void  gfx_end_frame(void);

/* 3D (world space) */
void gfx_box(vec3 mn, vec3 mx, rgb c);
void gfx_box_checker(vec3 mn, vec3 mx, rgb a, rgb b, float cell);
void gfx_floor(float x0, float z0, float x1, float z1, float tile, rgb a, rgb b);
void gfx_water(vec3 mn, vec3 mx, rgb c, int alpha);
int  gfx_project(vec3 p, float *sx, float *sy);

/* 2D (HUD space). Alpha: 0x80 = opaque. Text supports '\n'. */
u64  gfx_rgba(int r, int g, int b, int a);
u64  gfx_rgb(rgb c, int a);
void gfx_rect(float x0, float y0, float x1, float y1, u64 c);
void gfx_frame(float x0, float y0, float x1, float y1, float t, u64 c);
void gfx_tri(float x0, float y0, float x1, float y1, float x2, float y2, u64 c0, u64 c1, u64 c2);
void gfx_quad(float x0, float y0, float x1, float y1, float x2, float y2, float x3, float y3, u64 c);
void gfx_line(float x0, float y0, float x1, float y1, float w0, float w1, u64 c0, u64 c1);
void gfx_text(float x, float y, int scale, const char *s, u64 c);
void gfx_text_shadow(float x, float y, int scale, const char *s, u64 c);
int  gfx_text_width(const char *s, int scale);

#endif
