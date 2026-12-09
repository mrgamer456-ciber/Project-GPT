/*
 * Software 3D pipeline on top of gsKit: transform -> fog -> clip -> project,
 * then hand Gouraud triangles to the GS. Also a tiny 5x7 bitmap font for the HUD.
 */
#include <tamtypes.h>
#include <string.h>
#include <math.h>
#include <gsKit.h>
#include <dmaKit.h>
#include "gfx.h"

#define NEAR_Z   0.15f
#define ZSCALE   16000000.0f   /* 24-bit Z, GEQUAL test: bigger = closer */
#define HUD_Z    0xFFFFFF
#define SKY_Z    0
#define MAX_CLIP 16
#define FOV_X    (75.0f * 3.14159265f / 180.0f)

typedef struct { float x, y, z, r, g, b; } cvert;

static GSGLOBAL *gs;
static float fb_w, fb_h, cx, cy, fx, fy, gbx, gby, hsx, hsy;
static vec3 eye;
static float cyaw, syaw, cpit, spit, tpit;

static rgb FOG    = { 0.72f, 0.81f, 0.92f };
static rgb ZENITH = { 0.26f, 0.46f, 0.80f };
static float fog_start = 22.0f, fog_end = 58.0f;
static int poly_alpha = 0x80;

static const u8 *glyph_lut[128];

static inline u8 to_u8(float v)
{
    if (v <= 0.0f) return 0;
    if (v >= 1.0f) return 255;
    return (u8)(v * 255.0f);
}

u64 gfx_rgba(int r, int g, int b, int a) { return GS_SETREG_RGBAQ(r, g, b, a, 0x00); }
u64 gfx_rgb(rgb c, int a) { return GS_SETREG_RGBAQ(to_u8(c.r), to_u8(c.g), to_u8(c.b), a, 0x00); }

static void font_init(void);

void gfx_init(void)
{
    float tx;

    gs = gsKit_init_global();
    gs->PSM = GS_PSM_CT24;
    gs->PSMZ = GS_PSMZ_24;
    gs->ZBuffering = GS_SETTING_ON;
    gs->DoubleBuffering = GS_SETTING_ON;
    gs->PrimAlphaEnable = GS_SETTING_ON;

    dmaKit_init(D_CTRL_RELE_OFF, D_CTRL_MFD_OFF, D_CTRL_STS_UNSPEC,
                D_CTRL_STD_OFF, D_CTRL_RCYC_8, 1 << DMA_CHANNEL_GIF);
    dmaKit_chan_init(DMA_CHANNEL_GIF);

    gsKit_init_screen(gs);
    gsKit_mode_switch(gs, GS_ONESHOT);
    gsKit_set_test(gs, GS_ZTEST_ON);
    gsKit_set_primalpha(gs, GS_SETREG_ALPHA(0, 1, 0, 1, 0), 0);

    fb_w = gs->Width;
    fb_h = gs->Height;
    cx = fb_w * 0.5f;
    cy = fb_h * 0.5f;
    hsx = fb_w / HUD_W;
    hsy = fb_h / HUD_H;

    /* Framebuffer is shown on a 4:3 TV, so derive both focal lengths from that. */
    tx = tanf(FOV_X * 0.5f);
    fx = cx / tx;
    fy = cy / (tx * 0.75f);

    /* Guard band keeps projected coords well inside the GS's 12.4 fixed range. */
    gbx = 900.0f / fx;
    gby = 900.0f / fy;

    font_init();
}

float gfx_frame_dt(void)
{
    return gs->Mode == GS_MODE_PAL ? 1.0f / 50.0f : 1.0f / 60.0f;
}

void gfx_set_atmosphere(rgb zenith, rgb fog, float start, float end)
{
    ZENITH = zenith;
    FOG = fog;
    fog_start = start;
    fog_end = end;
}

float gfx_fog_end(void) { return fog_end; }

void gfx_begin_2d(void)
{
    gsKit_clear(gs, gfx_rgba(0, 0, 0, 0x80));
}

static void sky(void)
{
    float hy = cy + fy * tpit;
    float top;
    u64 cz = gfx_rgb(ZENITH, 0x80), ch = gfx_rgb(FOG, 0x80);

    hy = clampf(hy, -1.5f * fb_h, 2.5f * fb_h);
    top = hy - fb_h * 1.1f;

    if (top > 0.0f)
        gsKit_prim_sprite(gs, 0.0f, 0.0f, fb_w, top, SKY_Z, cz);
    gsKit_prim_triangle_gouraud_3d(gs, 0.0f, top, SKY_Z, fb_w, top, SKY_Z, fb_w, hy, SKY_Z, cz, cz, ch);
    gsKit_prim_triangle_gouraud_3d(gs, 0.0f, top, SKY_Z, fb_w, hy, SKY_Z, 0.0f, hy, SKY_Z, cz, ch, ch);
    if (hy < fb_h)
        gsKit_prim_sprite(gs, 0.0f, hy, fb_w, fb_h, SKY_Z, ch);
}

void gfx_begin_frame(vec3 e, float yaw, float pitch)
{
    eye = e;
    cyaw = cosf(yaw);
    syaw = sinf(yaw);
    cpit = cosf(pitch);
    spit = sinf(pitch);
    tpit = spit / cpit;

    gsKit_clear(gs, gfx_rgb(FOG, 0x80));
    sky();
}

void gfx_end_frame(void)
{
    gsKit_queue_exec(gs);
    gsKit_sync_flip(gs);
}

/* ---------------------------------------------------------------- 3D -- */

static void to_cam(vec3 p, rgb c, cvert *o)
{
    float dx = p.x - eye.x, dy = p.y - eye.y, dz = p.z - eye.z;
    float x1 = dx * cyaw - dz * syaw;
    float z1 = dx * syaw + dz * cyaw;
    float d = sqrtf(dx * dx + dy * dy + dz * dz);
    float f = clampf((d - fog_start) / (fog_end - fog_start), 0.0f, 1.0f);

    o->x = x1;
    o->y = dy * cpit - z1 * spit;
    o->z = dy * spit + z1 * cpit;
    o->r = c.r + (FOG.r - c.r) * f;
    o->g = c.g + (FOG.g - c.g) * f;
    o->b = c.b + (FOG.b - c.b) * f;
}

static float plane_dist(const cvert *v, int p)
{
    switch (p) {
    case 0:  return v->z - NEAR_Z;
    case 1:  return gbx * v->z - v->x;
    case 2:  return gbx * v->z + v->x;
    case 3:  return gby * v->z - v->y;
    default: return gby * v->z + v->y;
    }
}

static int clip_plane(const cvert *in, int n, cvert *out, int p)
{
    int i, m = 0;
    for (i = 0; i < n; i++) {
        const cvert *a = &in[i], *b = &in[(i + 1) % n];
        float da = plane_dist(a, p), db = plane_dist(b, p);
        if (da >= 0.0f)
            out[m++] = *a;
        if ((da >= 0.0f) != (db >= 0.0f)) {
            float t = da / (da - db);
            cvert *o = &out[m++];
            o->x = a->x + (b->x - a->x) * t;
            o->y = a->y + (b->y - a->y) * t;
            o->z = a->z + (b->z - a->z) * t;
            o->r = a->r + (b->r - a->r) * t;
            o->g = a->g + (b->g - a->g) * t;
            o->b = a->b + (b->b - a->b) * t;
        }
    }
    return m;
}

static void emit_poly(const cvert *v, int n)
{
    static cvert a[MAX_CLIP], b[MAX_CLIP];
    float sx[MAX_CLIP], sy[MAX_CLIP];
    int sz[MAX_CLIP];
    u64 col[MAX_CLIP];
    int i, p;

    memcpy(a, v, sizeof(cvert) * n);
    for (p = 0; p < 5; p++) {
        n = clip_plane(a, n, b, p);
        if (n < 3)
            return;
        memcpy(a, b, sizeof(cvert) * n);
    }

    for (i = 0; i < n; i++) {
        float iz = 1.0f / a[i].z;
        sx[i] = cx + fx * a[i].x * iz;
        sy[i] = cy - fy * a[i].y * iz;
        sz[i] = (int)(ZSCALE * NEAR_Z * iz);
        col[i] = GS_SETREG_RGBAQ(to_u8(a[i].r), to_u8(a[i].g), to_u8(a[i].b), poly_alpha, 0x00);
    }
    for (i = 1; i < n - 1; i++)
        gsKit_prim_triangle_gouraud_3d(gs,
            sx[0], sy[0], sz[0], sx[i], sy[i], sz[i], sx[i + 1], sy[i + 1], sz[i + 1],
            col[0], col[i], col[i + 1]);
}

static rgb shade(rgb c, float k) { rgb r = { c.r * k, c.g * k, c.b * k }; return r; }

/* Quad with a vertical gradient: a,b are the bottom edge, c,d the top edge. */
static void face(vec3 a, vec3 b, vec3 c, vec3 d, rgb bottom, rgb top)
{
    cvert v[4];
    to_cam(a, bottom, &v[0]);
    to_cam(b, bottom, &v[1]);
    to_cam(c, top, &v[2]);
    to_cam(d, top, &v[3]);
    emit_poly(v, 4);
}

void gfx_box(vec3 mn, vec3 mx, rgb c)
{
    /* Axis-aligned, so a face is visible exactly when the eye is on its outer side. */
    if (eye.y > mx.y) {
        rgb t = c;
        face(v3(mn.x, mx.y, mn.z), v3(mx.x, mx.y, mn.z), v3(mx.x, mx.y, mx.z), v3(mn.x, mx.y, mx.z), t, t);
    }
    if (eye.y < mn.y) {
        rgb t = shade(c, 0.45f);
        face(v3(mn.x, mn.y, mn.z), v3(mx.x, mn.y, mn.z), v3(mx.x, mn.y, mx.z), v3(mn.x, mn.y, mx.z), t, t);
    }
    if (eye.x > mx.x)
        face(v3(mx.x, mn.y, mn.z), v3(mx.x, mn.y, mx.z), v3(mx.x, mx.y, mx.z), v3(mx.x, mx.y, mn.z),
             shade(c, 0.85f * 0.78f), shade(c, 0.85f));
    if (eye.x < mn.x)
        face(v3(mn.x, mn.y, mx.z), v3(mn.x, mn.y, mn.z), v3(mn.x, mx.y, mn.z), v3(mn.x, mx.y, mx.z),
             shade(c, 0.62f * 0.78f), shade(c, 0.62f));
    if (eye.z > mx.z)
        face(v3(mx.x, mn.y, mx.z), v3(mn.x, mn.y, mx.z), v3(mn.x, mx.y, mx.z), v3(mx.x, mx.y, mx.z),
             shade(c, 0.74f * 0.78f), shade(c, 0.74f));
    if (eye.z < mn.z)
        face(v3(mn.x, mn.y, mn.z), v3(mx.x, mn.y, mn.z), v3(mx.x, mx.y, mn.z), v3(mn.x, mx.y, mn.z),
             shade(c, 0.68f * 0.78f), shade(c, 0.68f));
}

/* Horizontal tiled plane at height y; tiles beyond the fog or behind the camera are skipped. */
static void tiled_plane(float x0, float z0, float x1, float z1, float y, float tile, rgb a, rgb b)
{
    float fwx = syaw, fwz = cyaw;
    float range = fog_end + tile;
    int ix, iz, ix0, ix1, iz0, iz1;
    int nx = (int)((x1 - x0) / tile + 0.999f), nz = (int)((z1 - z0) / tile + 0.999f);

    /* Only walk the tiles inside the visible radius. */
    ix0 = (int)maxf(0.0f, (eye.x - range - x0) / tile);
    ix1 = (int)minf((float)nx, (eye.x + range - x0) / tile + 1.0f);
    iz0 = (int)maxf(0.0f, (eye.z - range - z0) / tile);
    iz1 = (int)minf((float)nz, (eye.z + range - z0) / tile + 1.0f);

    for (iz = iz0; iz < iz1; iz++) {
        for (ix = ix0; ix < ix1; ix++) {
            float tx0 = x0 + ix * tile, tz0 = z0 + iz * tile;
            float tx1 = minf(tx0 + tile, x1), tz1 = minf(tz0 + tile, z1);
            float dx = (tx0 + tx1) * 0.5f - eye.x, dz = (tz0 + tz1) * 0.5f - eye.z;
            rgb c;
            if (dx * dx + dz * dz > range * range)
                continue;
            if (dx * fwx + dz * fwz < -tile * 1.5f)
                continue;
            c = ((ix + iz) & 1) ? a : b;
            face(v3(tx0, y, tz0), v3(tx1, y, tz0), v3(tx1, y, tz1), v3(tx0, y, tz1), c, c);
        }
    }
}

void gfx_floor(float x0, float z0, float x1, float z1, float tile, rgb a, rgb b)
{
    tiled_plane(x0, z0, x1, z1, 0.0f, tile, a, b);
}

void gfx_water(vec3 mn, vec3 mx, rgb c, int alpha)
{
    rgb lo = shade(c, 0.7f);
    poly_alpha = alpha;
    tiled_plane(mn.x, mn.z, mx.x, mx.z, mx.y, 8.0f, c, c);
    if (eye.x > mx.x)
        face(v3(mx.x, mn.y, mn.z), v3(mx.x, mn.y, mx.z), v3(mx.x, mx.y, mx.z), v3(mx.x, mx.y, mn.z), lo, c);
    if (eye.x < mn.x)
        face(v3(mn.x, mn.y, mx.z), v3(mn.x, mn.y, mn.z), v3(mn.x, mx.y, mn.z), v3(mn.x, mx.y, mx.z), lo, c);
    if (eye.z > mx.z)
        face(v3(mx.x, mn.y, mx.z), v3(mn.x, mn.y, mx.z), v3(mn.x, mx.y, mx.z), v3(mx.x, mx.y, mx.z), lo, c);
    if (eye.z < mn.z)
        face(v3(mn.x, mn.y, mn.z), v3(mx.x, mn.y, mn.z), v3(mx.x, mx.y, mn.z), v3(mn.x, mx.y, mn.z), lo, c);
    poly_alpha = 0x80;
}

/* One box face split into an nu x nv checkerboard; o is a corner, u/v the edge vectors. */
static void face_grid(vec3 o, vec3 u, vec3 v, int nu, int nv, rgb ca, rgb cb, float k)
{
    int i, j;
    rgb a = shade(ca, k), b = shade(cb, k);
    for (j = 0; j < nv; j++) {
        for (i = 0; i < nu; i++) {
            vec3 p0 = v_add(o, v_add(v_scale(u, (float)i / nu), v_scale(v, (float)j / nv)));
            vec3 p1 = v_add(p0, v_scale(u, 1.0f / nu));
            vec3 p2 = v_add(p1, v_scale(v, 1.0f / nv));
            vec3 p3 = v_add(p0, v_scale(v, 1.0f / nv));
            rgb c = ((i + j) & 1) ? a : b;
            face(p0, p1, p2, p3, c, c);
        }
    }
}

static int cells(float len, float cell)
{
    int n = (int)(len / cell + 0.5f);
    return n < 1 ? 1 : (n > 8 ? 8 : n);
}

void gfx_box_checker(vec3 mn, vec3 mx, rgb a, rgb b, float cell)
{
    float dx = mx.x - mn.x, dy = mx.y - mn.y, dz = mx.z - mn.z;
    int nx = cells(dx, cell), ny = cells(dy, cell), nz = cells(dz, cell);

    if (eye.y > mx.y)
        face_grid(v3(mn.x, mx.y, mn.z), v3(dx, 0, 0), v3(0, 0, dz), nx, nz, a, b, 1.0f);
    if (eye.y < mn.y)
        face_grid(v3(mn.x, mn.y, mn.z), v3(dx, 0, 0), v3(0, 0, dz), nx, nz, a, b, 0.45f);
    if (eye.x > mx.x)
        face_grid(v3(mx.x, mn.y, mn.z), v3(0, 0, dz), v3(0, dy, 0), nz, ny, a, b, 0.85f);
    if (eye.x < mn.x)
        face_grid(v3(mn.x, mn.y, mn.z), v3(0, 0, dz), v3(0, dy, 0), nz, ny, a, b, 0.62f);
    if (eye.z > mx.z)
        face_grid(v3(mn.x, mn.y, mx.z), v3(dx, 0, 0), v3(0, dy, 0), nx, ny, a, b, 0.74f);
    if (eye.z < mn.z)
        face_grid(v3(mn.x, mn.y, mn.z), v3(dx, 0, 0), v3(0, dy, 0), nx, ny, a, b, 0.68f);
}

int gfx_project(vec3 p, float *sx, float *sy)
{
    cvert v;
    rgb c = { 0, 0, 0 };
    to_cam(p, c, &v);
    if (v.z < NEAR_Z)
        return 0;
    *sx = (cx + fx * v.x / v.z) / hsx;
    *sy = (cy - fy * v.y / v.z) / hsy;
    return 1;
}

/* ---------------------------------------------------------------- 2D -- */

void gfx_rect(float x0, float y0, float x1, float y1, u64 c)
{
    gsKit_prim_sprite(gs, x0 * hsx, y0 * hsy, x1 * hsx, y1 * hsy, HUD_Z, c);
}

void gfx_frame(float x0, float y0, float x1, float y1, float t, u64 c)
{
    gfx_rect(x0, y0, x1, y0 + t, c);
    gfx_rect(x0, y1 - t, x1, y1, c);
    gfx_rect(x0, y0 + t, x0 + t, y1 - t, c);
    gfx_rect(x1 - t, y0 + t, x1, y1 - t, c);
}

void gfx_tri(float x0, float y0, float x1, float y1, float x2, float y2, u64 c0, u64 c1, u64 c2)
{
    gsKit_prim_triangle_gouraud_3d(gs, x0 * hsx, y0 * hsy, HUD_Z, x1 * hsx, y1 * hsy, HUD_Z,
                                   x2 * hsx, y2 * hsy, HUD_Z, c0, c1, c2);
}

void gfx_quad(float x0, float y0, float x1, float y1, float x2, float y2, float x3, float y3, u64 c)
{
    gfx_tri(x0, y0, x1, y1, x2, y2, c, c, c);
    gfx_tri(x0, y0, x2, y2, x3, y3, c, c, c);
}

void gfx_line(float x0, float y0, float x1, float y1, float w0, float w1, u64 c0, u64 c1)
{
    float dx = x1 - x0, dy = y1 - y0;
    float l = sqrtf(dx * dx + dy * dy);
    float nx, ny;
    if (l < 0.01f)
        return;
    nx = -dy / l * 0.5f;
    ny = dx / l * 0.5f;
    gfx_tri(x0 + nx * w0, y0 + ny * w0, x1 + nx * w1, y1 + ny * w1, x1 - nx * w1, y1 - ny * w1, c0, c1, c1);
    gfx_tri(x0 + nx * w0, y0 + ny * w0, x1 - nx * w1, y1 - ny * w1, x0 - nx * w0, y0 - ny * w0, c0, c1, c0);
}

/* --------------------------------------------------------------- font -- */

typedef struct { char c; u8 rows[7]; } glyph_t;

static const glyph_t font[] = {
    { 'A', { 0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11 } },
    { 'B', { 0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E } },
    { 'C', { 0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E } },
    { 'D', { 0x1E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1E } },
    { 'E', { 0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F } },
    { 'F', { 0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10 } },
    { 'G', { 0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F } },
    { 'H', { 0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11 } },
    { 'I', { 0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E } },
    { 'J', { 0x07, 0x02, 0x02, 0x02, 0x02, 0x12, 0x0C } },
    { 'K', { 0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11 } },
    { 'L', { 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F } },
    { 'M', { 0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11 } },
    { 'N', { 0x11, 0x11, 0x19, 0x15, 0x13, 0x11, 0x11 } },
    { 'O', { 0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E } },
    { 'P', { 0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10 } },
    { 'Q', { 0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D } },
    { 'R', { 0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11 } },
    { 'S', { 0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E } },
    { 'T', { 0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04 } },
    { 'U', { 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E } },
    { 'V', { 0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04 } },
    { 'W', { 0x11, 0x11, 0x11, 0x15, 0x15, 0x15, 0x0A } },
    { 'X', { 0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11 } },
    { 'Y', { 0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04 } },
    { 'Z', { 0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F } },
    { '0', { 0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E } },
    { '1', { 0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E } },
    { '2', { 0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F } },
    { '3', { 0x1F, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0E } },
    { '4', { 0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02 } },
    { '5', { 0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E } },
    { '6', { 0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E } },
    { '7', { 0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08 } },
    { '8', { 0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E } },
    { '9', { 0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C } },
    { '.', { 0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C } },
    { ',', { 0x00, 0x00, 0x00, 0x00, 0x0C, 0x04, 0x08 } },
    { ':', { 0x00, 0x0C, 0x0C, 0x00, 0x0C, 0x0C, 0x00 } },
    { '-', { 0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00 } },
    { '+', { 0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00 } },
    { '/', { 0x01, 0x01, 0x02, 0x04, 0x08, 0x10, 0x10 } },
    { '(', { 0x02, 0x04, 0x08, 0x08, 0x08, 0x04, 0x02 } },
    { ')', { 0x08, 0x04, 0x02, 0x02, 0x02, 0x04, 0x08 } },
    { '!', { 0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x04 } },
    { '?', { 0x0E, 0x11, 0x01, 0x02, 0x04, 0x00, 0x04 } },
    { '>', { 0x08, 0x04, 0x02, 0x01, 0x02, 0x04, 0x08 } },
    { '<', { 0x02, 0x04, 0x08, 0x10, 0x08, 0x04, 0x02 } },
    { '=', { 0x00, 0x00, 0x1F, 0x00, 0x1F, 0x00, 0x00 } },
    { '[', { 0x0E, 0x08, 0x08, 0x08, 0x08, 0x08, 0x0E } },
    { ']', { 0x0E, 0x02, 0x02, 0x02, 0x02, 0x02, 0x0E } },
    { '%', { 0x18, 0x19, 0x02, 0x04, 0x08, 0x13, 0x03 } },
    { '\'', { 0x04, 0x04, 0x08, 0x00, 0x00, 0x00, 0x00 } },
    { '_', { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1F } },
    { '#', { 0x0A, 0x0A, 0x1F, 0x0A, 0x1F, 0x0A, 0x0A } },
    { '*', { 0x00, 0x04, 0x15, 0x0E, 0x15, 0x04, 0x00 } },
};

static void font_init(void)
{
    unsigned i;
    for (i = 0; i < sizeof(font) / sizeof(font[0]); i++)
        glyph_lut[(int)font[i].c] = font[i].rows;
}

int gfx_text_width(const char *s, int scale)
{
    int n = 0, best = 0;
    for (; *s; s++) {
        if (*s == '\n') n = 0;
        else if (++n > best) best = n;
    }
    return best ? best * 6 * scale - scale : 0;
}

void gfx_text(float x, float y, int scale, const char *s, u64 c)
{
    float x0 = x;
    for (; *s; s++, x += 6 * scale) {
        int ch = (unsigned char)*s, row;
        const u8 *g;
        if (ch == '\n') {
            x = x0 - 6 * scale;
            y += 10 * scale;
            continue;
        }
        if (ch >= 'a' && ch <= 'z')
            ch -= 32;
        if (ch >= 128 || !(g = glyph_lut[ch]))
            continue;
        for (row = 0; row < 7; row++) {
            int col = 0;
            /* Merge horizontal runs of lit pixels into one sprite. */
            while (col < 5) {
                int start;
                if (!(g[row] & (0x10 >> col))) { col++; continue; }
                start = col;
                while (col < 5 && (g[row] & (0x10 >> col)))
                    col++;
                gfx_rect(x + start * scale, y + row * scale, x + col * scale, y + (row + 1) * scale, c);
            }
        }
    }
}

void gfx_text_shadow(float x, float y, int scale, const char *s, u64 c)
{
    gfx_text(x + scale, y + scale, scale, s, gfx_rgba(0, 0, 0, 0x60));
    gfx_text(x, y, scale, s, c);
}
