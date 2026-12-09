// The PSP's sceGu / sceGum graphics API, implemented on the PlayStation 2.
//
// The PSP's GE transforms, lights and clips vertices itself. The PS2's GS only rasterises
// screen-space primitives, so this file does the GE's front end on the EE:
//   decode PSP vertex formats -> model/view/projection -> lighting, fog -> outcodes
//   -> clip against near plane and a guard band -> cull -> project -> GIF packets.
// The GS then rasterises with Gouraud shading, perspective-correct texturing, fog,
// alpha test/blend and a 16-bit Z buffer.
//
// Textures stay in the engine's PSP format (swizzled 8-bit paletted, 8888 CLUT). They're
// unswizzled and uploaded into GS memory the first time they're used, and kept there in a
// simple cache until it fills up.

#include <dmaKit.h>
#include <gsKit.h>
#include <kernel.h>
#include <malloc.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <tamtypes.h>

#include "gfx.h"
#include "pspgu.h"
#include "pspgum.h"

// --- GS registers and formats ---------------------------------------------------------------

enum {
    R_PRIM = 0x00, R_RGBAQ = 0x01, R_ST = 0x02, R_UV = 0x03, R_XYZF2 = 0x04, R_TEX0 = 0x06,
    R_CLAMP = 0x08, R_TEX1 = 0x14, R_XYOFFSET = 0x18, R_PRMODECONT = 0x1a, R_TEXA = 0x3b,
    R_FOGCOL = 0x3d, R_TEXFLUSH = 0x3f, R_SCISSOR = 0x40, R_ALPHA = 0x42, R_DIMX = 0x44,
    R_DTHE = 0x45, R_COLCLAMP = 0x46, R_TEST = 0x47, R_PABE = 0x49, R_FBA = 0x4a, R_FRAME = 0x4c,
    R_ZBUF = 0x4e, R_BITBLTBUF = 0x50, R_TRXPOS = 0x51, R_TRXREG = 0x52, R_TRXDIR = 0x53,
    R_FINISH = 0x61,
};
#define GIF_REG_AD 0xE
#define GIF_PACKED 0
#define GIF_REGLIST 1
#define GIF_IMAGE 2

enum { P_POINT, P_LINE, P_LINESTRIP, P_TRI, P_TRISTRIP, P_TRIFAN, P_SPRITE };

#define PSMCT32 0x00
#define PSMCT16S 0x0A
#define PSMT8 0x13
#define PSMZ16S 0x0A // ZBUF.PSM holds the low 4 bits of PSMZ16S (0x3A)

#define GS_CSR_REG (*(volatile u64 *)0x12001000)
#define CSR_FINISH 2

// From the PS2SDK's <dma.h>, which can't be included next to gsKit's dmaKit.h (both define the
// DMA_CHANNEL_* names).
int dma_channel_initialize(int channel, void *handler, int flags);
int dma_channel_wait(int channel, int timeout);
int dma_channel_send_normal(int channel, void *data, int qwc, int flags, int spr);

#define PAGE_BYTES 8192
#define VRAM_BYTES (4u * 1024u * 1024u)
#define CLUT_SLOTS 160 // 1KB each, at the top of VRAM
#define ZMAX 65535.0f
#define GUARD 3.0f // clip-space guard band: |x|,|y| <= GUARD * w keeps us well inside the GS's range

// --- Packet buffers -------------------------------------------------------------------------

#define PKT_QWORDS 60000 // DMA "normal" transfers carry at most 65535 qwords

static u64 *g_pkt[2];
static int g_pkt_cur;
static u64 *g_p, *g_pend;

// The open vertex run: one REGLIST GIF tag whose NLOOP is patched when the run closes.
static u64 *g_tag;
static int g_tag_verts;
static u64 g_tag_prim;
static int g_tag_layout;

enum { LAYOUT_STQ, LAYOUT_COLOR, LAYOUT_UV, NUM_LAYOUTS };
static const int k_layout_nreg[NUM_LAYOUTS] = {3, 2, 3};
static const u64 k_layout_regs[NUM_LAYOUTS] = {
    R_ST | (R_RGBAQ << 4) | (R_XYZF2 << 8),
    R_RGBAQ | (R_XYZF2 << 4),
    R_UV | (R_RGBAQ << 4) | (R_XYZF2 << 8),
};

static inline u64 gif_tag(u32 nloop, u32 eop, u32 pre, u64 prim, u32 flg, u32 nreg) {
    return (u64)nloop | ((u64)eop << 15) | ((u64)pre << 46) | (prim << 47) | ((u64)flg << 58) |
           ((u64)(nreg & 15) << 60);
}

// --- The VIF1 stream ------------------------------------------------------------------------
// Everything goes to the GS through VIF1, in one ordered stream: GIF packets built here ride in
// VIF DIRECT blocks (PATH2), and map geometry goes to the VU1 microprogram in vu1_map.vsm, which
// kicks its own GIF packets (PATH1). A FLUSH before each DIRECT block after VU work keeps the GS
// state changes in order with the triangles VU1 is still sending.

#define VIF_NOP 0x00000000u
#define VIF_STCYCL(cl, wl) ((0x01u << 24) | ((u32)(wl) << 8) | (u32)(cl))
#define VIF_OFFSET(o) ((0x02u << 24) | (u32)(o))
#define VIF_BASE(b) ((0x03u << 24) | (u32)(b))
#define VIF_MSCAL(a) ((0x14u << 24) | (u32)(a))
#define VIF_FLUSH (0x11u << 24)
#define VIF_DIRECT(q) ((0x50u << 24) | ((u32)(q) & 0xFFFF))
#define VIF_MPG(n, addr) ((0x4Au << 24) | (((u32)(n) & 0xFF) << 16) | (u32)(addr))
// UNPACK into VU memory; flg: address relative to the double-buffer TOPS; usn: unsigned
#define VIF_UNPACK(fmt, num, addr, flg, usn) \
    (((0x60u | (fmt)) << 24) | (((u32)(num) & 0xFF) << 16) | ((u32)(flg) << 15) | ((u32)(usn) << 14) | (u32)(addr))
#define UNPACK_V4_32 0x0C
#define UNPACK_V4_16 0x0D

static u32 *g_direct; // the open DIRECT code (its GIF data follows it), or NULL
static int g_vu_busy; // VU1 work was queued since the last FLUSH

static void close_run(void);

static void direct_close(void) {
    if (!g_direct) return;
    close_run();
    u64 *data = (u64 *)(g_direct + 1);
    int qw = (int)((g_p - data) / 2);
    if (qw == 0) {
        g_p = data - 2; // nothing was written: drop the header
    } else {
        *g_direct = VIF_DIRECT(qw);
    }
    g_direct = NULL;
}

// GIF data has to sit inside a DIRECT block; opens one (one qword of VIF codes) if needed
static inline void direct_open(void) {
    if (g_direct) return;
    u32 *w = (u32 *)g_p;
    w[0] = VIF_NOP;
    w[1] = VIF_NOP;
    w[2] = g_vu_busy ? VIF_FLUSH : VIF_NOP;
    w[3] = VIF_DIRECT(0);
    g_direct = &w[3];
    g_p += 2;
    g_vu_busy = 0;
}

static void pkt_kick(void) {
    close_run();
    direct_close();
    int qwc = (int)((g_p - g_pkt[g_pkt_cur]) / 2);
    if (qwc <= 0) return;
    FlushCache(0);
    dma_channel_wait(DMA_CHANNEL_VIF1, -1);
    dma_channel_send_normal(DMA_CHANNEL_VIF1, g_pkt[g_pkt_cur], qwc, 0, 0);
    // The other buffer was the previous transfer, which finished before this one started.
    g_pkt_cur ^= 1;
    g_p = g_pkt[g_pkt_cur];
    g_pend = g_p + PKT_QWORDS * 2;
}

// Room for n 64-bit words of GIF data; kicks the buffer (closing any open run) if needed.
static inline void need(int n) {
    if (g_p + n + 4 > g_pend) pkt_kick();
    direct_open();
}

static void close_run(void) {
    if (!g_tag) return;
    if (g_tag_verts == 0) {
        g_p = g_tag;
    } else {
        int nreg = k_layout_nreg[g_tag_layout];
        if ((g_tag_verts * nreg) & 1) *g_p++ = 0; // REGLIST data must end on a qword
        g_tag[0] = gif_tag(g_tag_verts, 1, 0, 0, GIF_REGLIST, nreg);
        g_tag[1] = k_layout_regs[g_tag_layout];
    }
    g_tag = NULL;
}

// Make sure a run with this prim/layout is open with room for 'verts' more vertices.
// A primitive is never split across runs: a new tag rewrites PRIM and resets the GS's vertex queue.
static void ensure_run(u64 prim, int layout, int verts) {
    int words = verts * k_layout_nreg[layout] + 8;
    if (g_tag && (g_tag_prim != prim || g_tag_layout != layout || g_tag_verts + verts > 30000)) close_run();
    if (g_p + words + 4 > g_pend) pkt_kick(); // closes the run too
    direct_open();
    if (!g_tag) {
        // The tag's PRIM field only applies in PACKED mode, so set PRIM with an A+D write first.
        *g_p++ = gif_tag(1, 1, 0, 0, GIF_PACKED, 1);
        *g_p++ = GIF_REG_AD;
        *g_p++ = prim;
        *g_p++ = R_PRIM;
        g_tag = g_p;
        g_p += 2;
        g_tag_verts = 0;
        g_tag_prim = prim;
        g_tag_layout = layout;
    }
}

static void ad(u32 reg, u64 value) {
    close_run();
    need(4);
    *g_p++ = gif_tag(1, 1, 0, 0, GIF_PACKED, 1);
    *g_p++ = GIF_REG_AD;
    *g_p++ = value;
    *g_p++ = reg;
}

// --- GS register cache ----------------------------------------------------------------------

enum { C_TEST, C_ALPHA, C_TEX0, C_TEX1, C_CLAMP, C_ZBUF, C_FOGCOL, C_FRAME, NUM_CACHED };
static const u32 k_cached_reg[NUM_CACHED] = {R_TEST, R_ALPHA, R_TEX0, R_TEX1, R_CLAMP, R_ZBUF, R_FOGCOL, R_FRAME};
static u64 g_reg[NUM_CACHED];
static int g_reg_valid[NUM_CACHED];

static inline void set_reg(int which, u64 v) {
    if (g_reg_valid[which] && g_reg[which] == v) return;
    ad(k_cached_reg[which], v);
    g_reg[which] = v;
    g_reg_valid[which] = 1;
}

static void invalidate_regs(void) { memset(g_reg_valid, 0, sizeof(g_reg_valid)); }

// --- Display --------------------------------------------------------------------------------

static GSGLOBAL *gs;
static int g_fb_w, g_fb_h;
static float g_cx, g_cy, g_sx2d, g_sy2d;
static u32 g_fbp_draw, g_zbp;
static float g_ofs_x, g_ofs_y; // window -> GS primitive coordinates
static u32 g_frame;

// --- sceGu state ----------------------------------------------------------------------------

static struct {
    unsigned char on[GU_MAX_STATE];
    int depth_mask;
    int alpha_func, alpha_ref;
    int blend_src, blend_dst;
    unsigned int blend_dfix;
    int tfx, tcc;
    int min_filter, mag_filter;
    int wrap_u, wrap_v;
    float tsu, tsv, tou, tov;
    int front_ccw;
    unsigned int material, ambient, light_color;
    ScePspFVector3 light_dir;
    float fog_near, fog_far;
    unsigned int fog_color;
    unsigned int clear_color, clear_depth;
    // texture binding
    int tex_psm, tex_swizzle, tex_w, tex_h, tex_tbw;
    const void *tex_data;
    const void *clut;
} G;

// Profiling counters for the debug overlay (this frame, and the last complete one)
#include <timer.h>
typedef struct {
    u64 draw_ticks, wait_ticks;
    int tris_in, tris_out, verts, uploads, upload_kb;
    int vu_lit_tris; // props and NPCs that went through vu1_lit.vsm
} GuProf;
static GuProf g_prof, g_prof_last;

// Flashlight: a spotlight from the eye along the view, added to vertex colours of depth-tested 3D
// geometry (the world's lighting is baked into vertices, so this is per-vertex too).
#define FLASH_RANGE 1100.0f
#define FLASH_COS_OUTER 0.82f // ~35 degrees half angle
static struct {
    int on;
    float ex, ey, ez, fx, fy, fz;
} g_flash;

void gu_flashlight(int on, const float eye[3], const float fwd[3]) {
    g_flash.on = on;
    if (!on) return;
    g_flash.ex = eye[0]; g_flash.ey = eye[1]; g_flash.ez = eye[2];
    g_flash.fx = fwd[0]; g_flash.fy = fwd[1]; g_flash.fz = fwd[2];
}

static ScePspFMatrix4 g_mat[4];
static int g_mat_mode = GU_MODEL;
static float g_near = 4.0f;
static float g_aspect = 4.0f / 3.0f;
int g_gu_cull_flip; // debug: flips which winding counts as front

// --- Matrix helpers (row-vector convention: p' = p * M) ---------------------------------------

static void mat_identity(ScePspFMatrix4 *m) {
    memset(m, 0, sizeof(*m));
    m->x.x = m->y.y = m->z.z = m->w.w = 1.0f;
}

static void mat_mul(ScePspFMatrix4 *r, const ScePspFMatrix4 *a, const ScePspFMatrix4 *b) {
    const float *A = (const float *)a, *B = (const float *)b;
    float R[16];
    for (int i = 0; i < 4; i++) {
        for (int j = 0; j < 4; j++) {
            R[i * 4 + j] = A[i * 4 + 0] * B[0 + j] + A[i * 4 + 1] * B[4 + j] + A[i * 4 + 2] * B[8 + j] + A[i * 4 + 3] * B[12 + j];
        }
    }
    memcpy(r, R, sizeof(R));
}

// cur = op * cur: op is applied to vertices first (like the PSP's gum functions)
static void mat_apply(const ScePspFMatrix4 *op) {
    mat_mul(&g_mat[g_mat_mode], op, &g_mat[g_mat_mode]);
}

void sceGumMatrixMode(int mode) { g_mat_mode = mode & 3; }
void sceGumLoadIdentity(void) { mat_identity(&g_mat[g_mat_mode]); }
void sceGumLoadMatrix(const ScePspFMatrix4 *m) { g_mat[g_mat_mode] = *m; }
void sceGumUpdateMatrix(void) {}

void sceGumTranslate(const ScePspFVector3 *v) {
    ScePspFMatrix4 t;
    mat_identity(&t);
    t.w.x = v->x;
    t.w.y = v->y;
    t.w.z = v->z;
    mat_apply(&t);
}

void sceGumPerspective(float fovy, float aspect, float znear, float zfar) {
    (void)aspect; // the PS2 picture is 4:3 (or 16:9 on a widescreen TV), not the PSP's 480:272
    float f = 1.0f / tanf(fovy * (3.14159265f / 360.0f));
    ScePspFMatrix4 p;
    memset(&p, 0, sizeof(p));
    p.x.x = f / g_aspect;
    p.y.y = f;
    p.z.z = (zfar + znear) / (znear - zfar);
    p.z.w = -1.0f;
    p.w.z = 2.0f * zfar * znear / (znear - zfar);
    g_near = znear;
    mat_apply(&p);
}

void sceGumLookAt(ScePspFVector3 *eye, ScePspFVector3 *center, ScePspFVector3 *up) {
    float fx = center->x - eye->x, fy = center->y - eye->y, fz = center->z - eye->z;
    float l = sqrtf(fx * fx + fy * fy + fz * fz);
    fx /= l; fy /= l; fz /= l;
    float sx = fy * up->z - fz * up->y, sy = fz * up->x - fx * up->z, sz = fx * up->y - fy * up->x;
    l = sqrtf(sx * sx + sy * sy + sz * sz);
    sx /= l; sy /= l; sz /= l;
    float ux = sy * fz - sz * fy, uy = sz * fx - sx * fz, uz = sx * fy - sy * fx;
    ScePspFMatrix4 m;
    m.x = (ScePspFVector4){sx, ux, -fx, 0.0f};
    m.y = (ScePspFVector4){sy, uy, -fy, 0.0f};
    m.z = (ScePspFVector4){sz, uz, -fz, 0.0f};
    m.w = (ScePspFVector4){-(sx * eye->x + sy * eye->y + sz * eye->z), -(ux * eye->x + uy * eye->y + uz * eye->z),
                           fx * eye->x + fy * eye->y + fz * eye->z, 1.0f};
    mat_apply(&m);
}

void gu_set_aspect(float aspect) { g_aspect = aspect; }

// --- Simple state setters -------------------------------------------------------------------

void sceGuEnable(int s) { if (s >= 0 && s < GU_MAX_STATE) G.on[s] = 1; }
void sceGuDisable(int s) { if (s >= 0 && s < GU_MAX_STATE) G.on[s] = 0; }
void sceGuColor(unsigned int c) { G.material = c; }
void sceGuAmbient(unsigned int c) { G.ambient = c; }
void sceGuLight(int light, int type, int comp, const ScePspFVector3 *p) {
    (void)type; (void)comp;
    if (light != 0) return;
    float l = sqrtf(p->x * p->x + p->y * p->y + p->z * p->z);
    if (l < 1e-6f) l = 1.0f;
    G.light_dir = (ScePspFVector3){p->x / l, p->y / l, p->z / l};
}
void sceGuLightColor(int light, int comp, unsigned int c) { (void)comp; if (light == 0) G.light_color = c; }
void sceGuFog(float n, float f, unsigned int c) { G.fog_near = n; G.fog_far = f; G.fog_color = c; }
void sceGuDepthMask(int mask) { G.depth_mask = mask; }
void sceGuDepthFunc(int f) { (void)f; } // always GEQUAL, as the engine sets it
void sceGuAlphaFunc(int func, int value, int mask) { (void)mask; G.alpha_func = func; G.alpha_ref = value; }
void sceGuBlendFunc(int op, int src, int dst, unsigned int sfix, unsigned int dfix) {
    (void)op; (void)sfix;
    G.blend_src = src;
    G.blend_dst = dst;
    G.blend_dfix = dfix;
}
void sceGuFrontFace(int order) { G.front_ccw = order == GU_CCW; }
void sceGuShadeModel(int m) { (void)m; }
void sceGuTexFunc(int tfx, int tcc) { G.tfx = tfx; G.tcc = tcc; }
void sceGuTexFilter(int min, int mag) { G.min_filter = min; G.mag_filter = mag; }
void sceGuTexWrap(int u, int v) { G.wrap_u = u; G.wrap_v = v; }
void sceGuTexScale(float u, float v) { G.tsu = u; G.tsv = v; }
void sceGuTexOffset(float u, float v) { G.tou = u; G.tov = v; }
void sceGuTexLevelMode(unsigned int mode, float bias) { (void)mode; (void)bias; }
void sceGuTexMode(int psm, int maxmips, int a2, int swizzle) {
    (void)maxmips; (void)a2;
    G.tex_psm = psm;
    G.tex_swizzle = swizzle;
}
// GS memory has about 2MB for textures after the frame buffers, so a mip-mapped texture bigger than
// this is drawn from its second level instead (full-resolution HL:S maps have a few 512x512 ones)
#define PS2_MAX_TEX 256

void sceGuTexImage(int level, int w, int h, int tbw, const void *data) {
    // Other mip levels aren't used on the PS2 yet
    if (level != 0 && !(level == 1 && (G.tex_w > PS2_MAX_TEX || G.tex_h > PS2_MAX_TEX))) return;
    G.tex_w = w;
    G.tex_h = h;
    G.tex_tbw = tbw;
    G.tex_data = data;
}
void sceGuTexFlush(void) {}
void sceGuClutMode(unsigned int cpsm, unsigned int shift, unsigned int mask, unsigned int a3) {
    (void)cpsm; (void)shift; (void)mask; (void)a3;
}
void sceGuClutLoad(int blocks, const void *cbp) { (void)blocks; G.clut = cbp; }
void sceGuClearColor(unsigned int c) { G.clear_color = c; }
void sceGuClearDepth(unsigned int d) { G.clear_depth = d; }

// --- Per-frame scratch memory (sceGuGetMemory) ----------------------------------------------

#define ARENA_BYTES (1024 * 1024)
static unsigned char *g_arena;
static int g_arena_used;

void *sceGuGetMemory(int size) {
    size = (size + 15) & ~15;
    if (g_arena_used + size > ARENA_BYTES) g_arena_used = 0; // only happens on absurd frames
    void *p = g_arena + g_arena_used;
    g_arena_used += size;
    return p;
}

// --- Texture cache in GS memory -------------------------------------------------------------

typedef struct {
    const void *data, *clut;
    u32 tbp, cbp; // in 256-byte blocks
    u16 w, h, tbw;
    u8 psm, used;
} TexEntry;

#define TEX_HASH 1024
static TexEntry g_tex[TEX_HASH];
static int g_tex_count;
static u32 g_vram_base, g_vram_next, g_vram_end; // bytes
static int g_clut_next;
static u32 g_clut_base;
static unsigned char *g_unswizzle; // scratch for the largest texture
#define UNSWIZZLE_BYTES (1024 * 1024) // a 512x512 32-bit texture; the engine's are 128x128 paletted or UI images

void gu_texture_cache_invalidate(void) {
    memset(g_tex, 0, sizeof(g_tex));
    g_tex_count = 0;
    g_vram_next = g_vram_base;
    g_clut_next = 0;
    g_reg_valid[C_TEX0] = 0;
}

static inline int ilog2(int v) {
    int n = 0;
    while ((1 << n) < v) n++;
    return n;
}

// Sends an image to GS memory: w x h pixels of psm at block address dbp with buffer width dbw.
static void upload_image(u32 dbp, u32 dbw, u32 psm, int w, int h, const void *data, int bytes) {
    ad(R_BITBLTBUF, ((u64)dbp << 32) | ((u64)dbw << 48) | ((u64)psm << 56));
    ad(R_TRXPOS, 0);
    ad(R_TRXREG, (u64)w | ((u64)h << 32));
    ad(R_TRXDIR, 0);
    const unsigned char *src = data;
    int qwords = bytes / 16;
    g_prof.uploads++;
    g_prof.upload_kb += bytes / 1024;
    while (qwords > 0) {
        int n = qwords > 16000 ? 16000 : qwords;
        need(2 + n * 2);
        *g_p++ = gif_tag(n, 1, 0, 0, GIF_IMAGE, 0);
        *g_p++ = 0;
        memcpy(g_p, src, (size_t)n * 16);
        g_p += n * 2;
        src += n * 16;
        qwords -= n;
    }
}

// PSP swizzle: 16-byte x 8-row blocks stored one after another.
static const void *unswizzle(const unsigned char *in, int width_bytes, int h) {
    int bw = width_bytes / 16;
    unsigned char *out = g_unswizzle;
    for (int by = 0; by < h / 8; by++) {
        for (int bx = 0; bx < bw; bx++) {
            const unsigned char *blk = in + ((by * bw + bx) * 128);
            for (int r = 0; r < 8; r++) memcpy(out + (by * 8 + r) * width_bytes + bx * 16, blk + r * 16, 16);
        }
    }
    return out;
}

static inline u32 halve_alpha(u32 c) {
    u32 a = c >> 24;
    return (c & 0x00FFFFFFu) | (((a + 1) >> 1) << 24);
}

static u32 vram_alloc(u32 bytes) {
    u32 a = (g_vram_next + PAGE_BYTES - 1) & ~(PAGE_BYTES - 1);
    if (a + bytes > g_vram_end) return 0xFFFFFFFFu;
    g_vram_next = a + bytes;
    return a;
}

static TexEntry *upload_texture(TexEntry *e) {
    int w = G.tex_w, h = G.tex_h;
    int t8 = G.tex_psm == GU_PSM_T8;
    if (w * h * (t8 ? 1 : 4) > UNSWIZZLE_BYTES) return NULL; // too big for the scratch buffer: drawn untextured
    u32 tbw = t8 ? (u32)((w + 127) / 128) * 2 : (u32)((w + 63) / 64);
    u32 bytes = t8 ? (tbw / 2) * ((h + 63) / 64) * PAGE_BYTES : tbw * ((h + 31) / 32) * PAGE_BYTES;
    u32 addr = vram_alloc(bytes);
    if (addr == 0xFFFFFFFFu || (t8 && g_clut_next >= CLUT_SLOTS) || g_tex_count > TEX_HASH * 3 / 4) {
        // Full: start over. Earlier draws this frame are already ahead of us in the GIF stream.
        const void *data = e->data, *clut = e->clut;
        gu_texture_cache_invalidate();
        unsigned int hsh = (((unsigned int)data >> 4) ^ ((unsigned int)clut >> 6)) * 2654435761u >> 22;
        e = &g_tex[hsh & (TEX_HASH - 1)];
        e->data = data;
        e->clut = clut;
        addr = vram_alloc(bytes);
        if (addr == 0xFFFFFFFFu) return NULL;
    }
    e->tbp = addr / 256;
    e->tbw = (u16)tbw;
    e->w = (u16)w;
    e->h = (u16)h;
    e->psm = t8 ? PSMT8 : PSMCT32;
    e->used = 1;
    g_tex_count++;

    if (t8) {
        const void *pix = G.tex_swizzle ? unswizzle(G.tex_data, w, h) : G.tex_data;
        upload_image(e->tbp, tbw, PSMT8, w, h, pix, w * h);
        // CLUT as a 16x16 32-bit image; CSM1 order swaps bits 3 and 4 of the index; GS alpha is 0..128
        static u32 __attribute__((aligned(16))) clut[256];
        const u32 *src = G.clut;
        for (int i = 0; i < 256; i++) {
            int j = (i & 0xE7) | ((i & 0x08) << 1) | ((i & 0x10) >> 1);
            clut[i] = halve_alpha(src[j]);
        }
        e->cbp = (g_clut_base + (u32)g_clut_next * 1024) / 256;
        g_clut_next++;
        upload_image(e->cbp, 1, PSMCT32, 16, 16, clut, 1024);
    } else {
        const u32 *src = G.tex_swizzle ? unswizzle(G.tex_data, w * 4, h) : G.tex_data;
        u32 *tmp = (u32 *)g_unswizzle; // in-place is fine: unswizzle already wrote there, or we copy
        for (int i = 0; i < w * h; i++) tmp[i] = halve_alpha(src[i]);
        upload_image(e->tbp, tbw, PSMCT32, w, h, tmp, w * h * 4);
    }
    ad(R_TEXFLUSH, 0);
    return e;
}

// Finds (or uploads) the bound texture and returns its TEX0 value. 0 = can't texture.
static u64 bind_texture(void) {
    if (!G.tex_data || G.tex_w < 8 || G.tex_h < 8 || G.tex_w > 1024 || G.tex_h > 1024) return 0;
    if (G.tex_psm != GU_PSM_T8 && G.tex_psm != GU_PSM_8888) return 0;
    const void *clut = G.tex_psm == GU_PSM_T8 ? G.clut : NULL;
    if (G.tex_psm == GU_PSM_T8 && !clut) return 0;
    unsigned int hsh = (((unsigned int)G.tex_data >> 4) ^ ((unsigned int)clut >> 6)) * 2654435761u >> 22;
    TexEntry *e = NULL;
    for (int probe = 0; probe < TEX_HASH; probe++) {
        TexEntry *c = &g_tex[(hsh + probe) & (TEX_HASH - 1)];
        if (!c->used) {
            c->data = G.tex_data;
            c->clut = clut;
            e = upload_texture(c);
            break;
        }
        if (c->data == G.tex_data && c->clut == clut && c->w == G.tex_w && c->h == G.tex_h) {
            e = c;
            break;
        }
    }
    if (!e) return 0;
    u64 tfx = (G.tfx == GU_TFX_REPLACE || G.tfx == GU_TFX_DECAL) ? 1 : 0;
    u64 tex0 = (u64)e->tbp | ((u64)e->tbw << 14) | ((u64)e->psm << 20) | ((u64)ilog2(e->w) << 26) |
               ((u64)ilog2(e->h) << 30) | ((u64)(G.tcc ? 1 : 0) << 34) | (tfx << 35);
    if (e->psm == PSMT8) tex0 |= ((u64)e->cbp << 37) | ((u64)PSMCT32 << 51) | (1ull << 61); // CLD=1: load CLUT
    return tex0;
}

// --- Draw state -> GS registers -------------------------------------------------------------

typedef struct {
    int is2d, textured, fog, lighting;
    int color_mode; // 0: tex, halve rgb  1: tex, 2x  2: no tex  3: no tex, 2x
    u64 prim_bits;  // IIP/TME/FGE/ABE/FST
} DrawMode;

static void apply_state(DrawMode *dm) {
    u64 tex0 = 0;
    dm->textured = G.on[GU_TEXTURE_2D] && (tex0 = bind_texture()) != 0;
    dm->fog = !dm->is2d && G.on[GU_FOG] && G.fog_far > G.fog_near;
    dm->lighting = !dm->is2d && G.on[GU_LIGHTING];
    int frag2x = G.on[GU_FRAGMENT_2X];
    dm->color_mode = dm->textured ? (frag2x ? 1 : 0) : (frag2x ? 3 : 2);

    // Alpha test: the GS compares texture-modulated alpha in 0..128, the PSP in 0..255
    static const u8 atst[8] = {0, 1, 4, 7, 2, 3, 6, 5};
    int ate = G.on[GU_ALPHA_TEST];
    int ztest = G.on[GU_DEPTH_TEST];
    u64 test = (u64)ate | ((u64)atst[G.alpha_func & 7] << 1) | ((u64)((G.alpha_ref + 1) >> 1) << 4) |
               (1ull << 16) | ((u64)(ztest ? 2 : 1) << 17);
    set_reg(C_TEST, test);

    int blend = G.on[GU_BLEND];
    if (blend) {
        // (Cs - Cd) * As + Cd, or additive (Cs - 0) * As + Cd for GU_FIX with a white destination
        int additive = G.blend_dst == GU_FIX && (G.blend_dfix & 0xFFFFFF) == 0xFFFFFF;
        set_reg(C_ALPHA, additive ? (0 | (2 << 2) | (0 << 4) | (1 << 6)) : (0 | (1 << 2) | (0 << 4) | (1 << 6)));
    }
    int zwrite = ztest && !G.depth_mask;
    set_reg(C_ZBUF, (u64)g_zbp | ((u64)PSMZ16S << 24) | ((u64)(zwrite ? 0 : 1) << 32));
    set_reg(C_FRAME, (u64)g_fbp_draw | ((u64)(g_fb_w / 64) << 16) | ((u64)PSMCT16S << 24));

    if (dm->textured) {
        set_reg(C_TEX0, tex0);
        int lin_min = G.min_filter & 1, lin_mag = G.mag_filter & 1;
        set_reg(C_TEX1, ((u64)lin_mag << 5) | ((u64)lin_min << 6));
        set_reg(C_CLAMP, (u64)(G.wrap_u == GU_CLAMP ? 1 : 0) | ((u64)(G.wrap_v == GU_CLAMP ? 1 : 0) << 2));
    }
    if (dm->fog) {
        u32 c = G.fog_color;
        set_reg(C_FOGCOL, (u64)(c & 0xFF) | ((u64)((c >> 8) & 0xFF) << 8) | ((u64)((c >> 16) & 0xFF) << 16));
    }
    dm->prim_bits = (1ull << 3) | ((u64)dm->textured << 4) | ((u64)dm->fog << 5) | ((u64)blend << 6) |
                    ((u64)(dm->is2d && dm->textured) << 8);
}

static inline u32 convert_color(u32 c, int mode) {
    u32 a = ((c >> 24) + 1) >> 1;
    u32 rgb = c & 0x00FFFFFFu;
    if (mode == 0) {
        rgb = (rgb >> 1) & 0x007F7F7Fu;
    } else if (mode == 3) {
        u32 r = (c & 0xFF) * 2, g = ((c >> 8) & 0xFF) * 2, b = ((c >> 16) & 0xFF) * 2;
        rgb = (r > 255 ? 255 : r) | ((g > 255 ? 255 : g) << 8) | ((b > 255 ? 255 : b) << 16);
    }
    return rgb | (a << 24);
}

// --- Vertex formats -------------------------------------------------------------------------

typedef struct {
    int size;
    int tex_t, col_t, nrm_t, pos_t;
    int tex_o, col_o, nrm_o, pos_o;
} VFmt;

static void vfmt_parse(int vtype, VFmt *f) {
    static const int tsz[4] = {0, 2, 4, 8}, tal[4] = {1, 1, 2, 4};
    static const int nsz[4] = {0, 3, 6, 12}, nal[4] = {1, 1, 2, 4};
    int ofs = 0, maxa = 1;
    f->tex_t = vtype & 3;
    f->col_t = (vtype >> 2) & 7;
    f->nrm_t = (vtype >> 5) & 3;
    f->pos_t = (vtype >> 7) & 3;
#define PLACE(present, sz, al, out)                    \
    if (present) {                                     \
        ofs = (ofs + (al) - 1) & ~((al) - 1);          \
        out = ofs;                                     \
        ofs += (sz);                                   \
        if ((al) > maxa) maxa = (al);                  \
    }
    PLACE(f->tex_t, tsz[f->tex_t], tal[f->tex_t], f->tex_o);
    PLACE(f->col_t, f->col_t == 7 ? 4 : 2, f->col_t == 7 ? 4 : 2, f->col_o);
    PLACE(f->nrm_t, nsz[f->nrm_t], nal[f->nrm_t], f->nrm_o);
    PLACE(f->pos_t, nsz[f->pos_t], nal[f->pos_t], f->pos_o);
#undef PLACE
    f->size = (ofs + maxa - 1) & ~(maxa - 1);
}

static inline void read3(const unsigned char *p, int t, float *x, float *y, float *z) {
    if (t == 3) {
        const float *v = (const float *)p;
        *x = v[0]; *y = v[1]; *z = v[2];
    } else if (t == 2) {
        const s16 *v = (const s16 *)p;
        *x = v[0] * (1.0f / 32768.0f); *y = v[1] * (1.0f / 32768.0f); *z = v[2] * (1.0f / 32768.0f);
    } else {
        const s8 *v = (const s8 *)p;
        *x = v[0] * (1.0f / 128.0f); *y = v[1] * (1.0f / 128.0f); *z = v[2] * (1.0f / 128.0f);
    }
}

static inline void read_uv(const unsigned char *p, int t, float *u, float *v) {
    if (t == 3) {
        const float *f = (const float *)p;
        *u = f[0]; *v = f[1];
    } else if (t == 2) {
        const u16 *s = (const u16 *)p;
        *u = s[0] * (1.0f / 32768.0f); *v = s[1] * (1.0f / 32768.0f);
    } else {
        *u = p[0] * (1.0f / 128.0f); *v = p[1] * (1.0f / 128.0f);
    }
}

static inline u32 read_color(const unsigned char *p, int t) {
    if (t == 7) return *(const u32 *)p;
    u16 c = *(const u16 *)p;
    if (t == 4) return 0xFF000000u | ((c & 0x1F) << 3) | (((c >> 5) & 0x3F) << 10) | (((c >> 11) & 0x1F) << 19);
    if (t == 5) return ((c & 0x8000) ? 0xFF000000u : 0) | ((c & 0x1F) << 3) | (((c >> 5) & 0x1F) << 11) | (((c >> 10) & 0x1F) << 19);
    return ((u32)(c >> 12) << 28) | ((c & 0xF) << 4) | (((c >> 4) & 0xF) << 12) | (((c >> 8) & 0xF) << 20);
}

// --- Transform ------------------------------------------------------------------------------

typedef struct {
    float x, y, z, w;
    float u, v;
    u32 c;
    float f;
    int oc;
} TV;

#define TV_CACHE 8192
static TV g_tv[TV_CACHE];

typedef struct {
    VFmt fmt;
    DrawMode dm;
    ScePspFMatrix4 mvp;
    const ScePspFMatrix4 *model;
    float fog_k;
    u32 lit_amb[3], lit_sun[3];
    int flash;         // apply the flashlight to this draw
    float flash_gain;  // colour units added at full strength (vertex colours are 2x on the map)
} Ctx;

static inline int outcode(const TV *t) {
    int oc = 0;
    float gw = GUARD * t->w;
    if (t->w < g_near) oc |= 1;
    if (t->x > gw) oc |= 2;
    if (t->x < -gw) oc |= 4;
    if (t->y > gw) oc |= 8;
    if (t->y < -gw) oc |= 16;
    return oc;
}

static void xform(const Ctx *c, const unsigned char *vp, TV *o) {
    const VFmt *f = &c->fmt;
    float px, py, pz;
    read3(vp + f->pos_o, f->pos_t, &px, &py, &pz);
    const float *m = (const float *)&c->mvp;
    o->x = px * m[0] + py * m[4] + pz * m[8] + m[12];
    o->y = px * m[1] + py * m[5] + pz * m[9] + m[13];
    o->z = px * m[2] + py * m[6] + pz * m[10] + m[14];
    o->w = px * m[3] + py * m[7] + pz * m[11] + m[15];
    if (c->dm.textured && f->tex_t) {
        float u, v;
        read_uv(vp + f->tex_o, f->tex_t, &u, &v);
        o->u = u * G.tsu + G.tou;
        o->v = v * G.tsv + G.tov;
    } else {
        o->u = o->v = 0.0f;
    }
    u32 col = f->col_t ? read_color(vp + f->col_o, f->col_t) : G.material;
    if (c->dm.lighting && f->nrm_t) {
        float nx, ny, nz;
        read3(vp + f->nrm_o, f->nrm_t, &nx, &ny, &nz);
        const ScePspFMatrix4 *mm = c->model;
        float wx = nx * mm->x.x + ny * mm->y.x + nz * mm->z.x;
        float wy = nx * mm->x.y + ny * mm->y.y + nz * mm->z.y;
        float wz = nx * mm->x.z + ny * mm->y.z + nz * mm->z.z;
        float l2 = wx * wx + wy * wy + wz * wz;
        float d = wx * G.light_dir.x + wy * G.light_dir.y + wz * G.light_dir.z;
        d = d > 0.0f && l2 > 1e-8f ? d / sqrtf(l2) : 0.0f;
        int di = (int)(d * 256.0f);
        u32 out = col & 0xFF000000u;
        for (int k = 0; k < 3; k++) {
            u32 mat = (col >> (k * 8)) & 0xFF;
            u32 light = c->lit_amb[k] + ((c->lit_sun[k] * (u32)di) >> 8);
            u32 v = (mat * light) / 255;
            out |= (v > 255 ? 255 : v) << (k * 8);
        }
        col = out;
    }
    if (c->flash) {
        const ScePspFMatrix4 *mm = c->model;
        float dx = px * mm->x.x + py * mm->y.x + pz * mm->z.x + mm->w.x - g_flash.ex;
        float dy = px * mm->x.y + py * mm->y.y + pz * mm->z.y + mm->w.y - g_flash.ey;
        float dz = px * mm->x.z + py * mm->y.z + pz * mm->z.z + mm->w.z - g_flash.ez;
        float d2 = dx * dx + dy * dy + dz * dz;
        if (d2 < FLASH_RANGE * FLASH_RANGE) {
            float d = sqrtf(d2) + 1.0f;
            float ca = (dx * g_flash.fx + dy * g_flash.fy + dz * g_flash.fz) / d;
            if (ca > FLASH_COS_OUTER) {
                float cone = (ca - FLASH_COS_OUTER) * (1.0f / (1.0f - FLASH_COS_OUTER));
                float fall = 1.0f - d * (1.0f / FLASH_RANGE);
                float k = cone * (2.0f - cone) * fall * fall * c->flash_gain;
                static const float tint[3] = {1.0f, 0.95f, 0.82f}; // warm white
                u32 out = col & 0xFF000000u;
                for (int ch = 0; ch < 3; ch++) {
                    int v = (int)((col >> (ch * 8)) & 0xFF) + (int)(k * tint[ch]);
                    out |= (u32)(v > 255 ? 255 : v) << (ch * 8);
                }
                col = out;
            }
        }
    }
    o->c = col;
    o->f = c->dm.fog ? (G.fog_far - o->w) * c->fog_k : 1.0f;
    o->oc = outcode(o);
}

// --- Emitting primitives --------------------------------------------------------------------

static inline u64 pack_xyzf(float sx, float sy, u32 z, float fog) {
    u32 X = (u32)((sx + g_ofs_x) * 16.0f), Y = (u32)((sy + g_ofs_y) * 16.0f);
    int F = fog >= 1.0f ? 255 : (fog <= 0.0f ? 0 : (int)(fog * 255.0f));
    return (u64)(X & 0xFFFF) | ((u64)(Y & 0xFFFF) << 16) | ((u64)z << 32) | ((u64)F << 56);
}

typedef struct {
    float sx, sy, q;
    u32 z;
} SP;

static inline void project(const TV *t, SP *s) {
    float iw = 1.0f / t->w;
    s->sx = g_cx + t->x * iw * g_cx;
    s->sy = g_cy - t->y * iw * g_cy;
    s->q = iw;
    float z = ZMAX * g_near * 0.98f * iw;
    s->z = z >= ZMAX ? 65535u : (u32)z;
}

static inline void put_vertex(const Ctx *c, const TV *t, const SP *s) {
    union { float f; u32 u; } q = {s->q}, ss = {t->u * s->q}, tt = {t->v * s->q};
    u64 rgbaq = convert_color(t->c, c->dm.color_mode);
    if (c->dm.textured) {
        *g_p++ = (u64)ss.u | ((u64)tt.u << 32);
        *g_p++ = rgbaq | ((u64)q.u << 32);
    } else {
        *g_p++ = rgbaq | (0x3F800000ull << 32);
    }
    *g_p++ = pack_xyzf(s->sx, s->sy, s->z, t->f);
    g_tag_verts++;
}

static inline int front_facing(const SP *a, const SP *b, const SP *c) {
    float area = (b->sx - a->sx) * (c->sy - a->sy) - (c->sx - a->sx) * (b->sy - a->sy);
    int ccw_front = G.front_ccw ^ g_gu_cull_flip;
    return ccw_front ? area < 0.0f : area > 0.0f;
}

static TV lerp_tv(const TV *a, const TV *b, float t) {
    TV o;
    o.x = a->x + (b->x - a->x) * t;
    o.y = a->y + (b->y - a->y) * t;
    o.z = a->z + (b->z - a->z) * t;
    o.w = a->w + (b->w - a->w) * t;
    o.u = a->u + (b->u - a->u) * t;
    o.v = a->v + (b->v - a->v) * t;
    o.f = a->f + (b->f - a->f) * t;
    u32 c = 0;
    for (int s = 0; s < 32; s += 8) {
        float ca = (float)((a->c >> s) & 0xFF), cb = (float)((b->c >> s) & 0xFF);
        c |= ((u32)(ca + (cb - ca) * t) & 0xFF) << s;
    }
    o.c = c;
    o.oc = 0;
    return o;
}

static inline float plane_d(const TV *v, int p) {
    switch (p) {
    case 0: return v->w - g_near;
    case 1: return GUARD * v->w - v->x;
    case 2: return GUARD * v->w + v->x;
    case 3: return GUARD * v->w - v->y;
    default: return GUARD * v->w + v->y;
    }
}

static int clip_against(const TV *in, int n, TV *out, int p) {
    int m = 0;
    for (int i = 0; i < n; i++) {
        const TV *a = &in[i], *b = &in[(i + 1) % n];
        float da = plane_d(a, p), db = plane_d(b, p);
        if (da >= 0.0f) out[m++] = *a;
        if ((da >= 0.0f) != (db >= 0.0f)) out[m++] = lerp_tv(a, b, da / (da - db));
    }
    return m;
}

static void emit_tri(const Ctx *c, const TV *a, const TV *b, const TV *d, int cull) {
    int oc_and = a->oc & b->oc & d->oc, oc_or = a->oc | b->oc | d->oc;
    if (oc_and) return;
    u64 prim = P_TRI | c->dm.prim_bits;
    int layout = c->dm.textured ? LAYOUT_STQ : LAYOUT_COLOR;
    if (!oc_or) {
        SP sa, sb, sd;
        project(a, &sa);
        project(b, &sb);
        project(d, &sd);
        if (cull && !front_facing(&sa, &sb, &sd)) return;
        g_prof.tris_out++;
        ensure_run(prim, layout, 3);
        put_vertex(c, a, &sa);
        put_vertex(c, b, &sb);
        put_vertex(c, d, &sd);
        return;
    }
    TV buf_a[12], buf_b[12];
    TV *cur = buf_a, *nxt = buf_b;
    cur[0] = *a;
    cur[1] = *b;
    cur[2] = *d;
    int n = 3;
    for (int p = 0; p < 5 && n >= 3; p++) {
        if (!(oc_or & (1 << p))) continue;
        n = clip_against(cur, n, nxt, p);
        TV *tmp = cur;
        cur = nxt;
        nxt = tmp;
    }
    if (n < 3) return;
    SP sp[12];
    for (int i = 0; i < n; i++) project(&cur[i], &sp[i]);
    if (cull && !front_facing(&sp[0], &sp[1], &sp[2])) return;
    ensure_run(prim, layout, (n - 2) * 3);
    for (int i = 1; i < n - 1; i++) {
        put_vertex(c, &cur[0], &sp[0]);
        put_vertex(c, &cur[i], &sp[i]);
        put_vertex(c, &cur[i + 1], &sp[i + 1]);
    }
}

static void emit_line(const Ctx *c, const TV *a, const TV *b) {
    if (a->oc & b->oc) return;
    TV p0 = *a, p1 = *b;
    int oc_or = a->oc | b->oc;
    for (int p = 0; p < 5; p++) {
        if (!(oc_or & (1 << p))) continue;
        float d0 = plane_d(&p0, p), d1 = plane_d(&p1, p);
        if (d0 < 0.0f && d1 < 0.0f) return;
        if (d0 < 0.0f) p0 = lerp_tv(&p0, &p1, d0 / (d0 - d1));
        else if (d1 < 0.0f) p1 = lerp_tv(&p0, &p1, d0 / (d0 - d1));
    }
    SP s0, s1;
    project(&p0, &s0);
    project(&p1, &s1);
    ensure_run(P_LINE | c->dm.prim_bits, c->dm.textured ? LAYOUT_STQ : LAYOUT_COLOR, 2);
    put_vertex(c, &p0, &s0);
    put_vertex(c, &p1, &s1);
}

// --- 2D (GU_TRANSFORM_2D): PSP screen pixels, scaled to the PS2 frame buffer -------------------

static void draw_2d(Ctx *c, int prim, int count, const void *indices, const unsigned char *verts) {
    const VFmt *f = &c->fmt;
    int textured = c->dm.textured;
    int layout = textured ? LAYOUT_UV : LAYOUT_COLOR;
    int idx16 = indices != NULL;
    // Fetch everything into screen-space records first, then assemble primitives.
    for (int base = 0; base < count;) {
        int n = count - base;
        if (n > 1024) n = 1024 - (1024 % 6); // keep whole sprites/triangles in a chunk
        static struct { float x, y, u, v; u32 c; } sv[1024];
        for (int i = 0; i < n; i++) {
            int vi = idx16 ? ((const u16 *)indices)[base + i] : base + i;
            const unsigned char *vp = verts + vi * f->size;
            float px, py, pz;
            read3(vp + f->pos_o, f->pos_t, &px, &py, &pz);
            sv[i].x = px * g_sx2d;
            sv[i].y = py * g_sy2d;
            if (textured && f->tex_t) read_uv(vp + f->tex_o, f->tex_t, &sv[i].u, &sv[i].v);
            sv[i].c = convert_color(f->col_t ? read_color(vp + f->col_o, f->col_t) : G.material, c->dm.color_mode);
        }
#define PUT(k)                                                                                   \
    do {                                                                                         \
        if (textured) *g_p++ = (u64)((u32)(sv[k].u * 16.0f) & 0x3FFF) | ((u64)((u32)(sv[k].v * 16.0f) & 0x3FFF) << 16); \
        *g_p++ = (u64)sv[k].c | (0x3F800000ull << 32);                                           \
        *g_p++ = pack_xyzf(sv[k].x, sv[k].y, 0, 1.0f);                                           \
        g_tag_verts++;                                                                           \
    } while (0)
        if (prim == GU_SPRITES) {
            for (int i = 0; i + 1 < n; i += 2) {
                ensure_run(P_SPRITE | c->dm.prim_bits, layout, 2);
                PUT(i);
                PUT(i + 1);
            }
        } else if (prim == GU_TRIANGLES) {
            for (int i = 0; i + 2 < n; i += 3) {
                ensure_run(P_TRI | c->dm.prim_bits, layout, 3);
                PUT(i);
                PUT(i + 1);
                PUT(i + 2);
            }
        } else if (prim == GU_TRIANGLE_STRIP || prim == GU_TRIANGLE_FAN) {
            for (int i = 2; i < n; i++) {
                ensure_run(P_TRI | c->dm.prim_bits, layout, 3);
                if (prim == GU_TRIANGLE_FAN) {
                    PUT(0);
                } else {
                    PUT(i - 2);
                }
                PUT(i - 1);
                PUT(i);
            }
        } else if (prim == GU_LINES || prim == GU_LINE_STRIP) {
            int step = prim == GU_LINES ? 2 : 1;
            for (int i = 0; i + 1 < n; i += step) {
                ensure_run(P_LINE | c->dm.prim_bits, layout, 2);
                PUT(i);
                PUT(i + 1);
            }
        }
#undef PUT
        base += n;
        if (prim != GU_SPRITES && prim != GU_TRIANGLES && prim != GU_LINES) break; // strips/fans: one chunk
    }
}

// --- VU1 path for map geometry (vu1_map.vsm) -------------------------------------------------
// The map's batches are indexed 16-byte vertices with baked colours. When a batch's bounding box
// is entirely in front of the near plane and inside the guard band, none of its triangles need
// clipping, so the EE just gathers each triangle's raw vertices and VU1 does the rest.

extern u32 vu1_map_start __attribute__((section(".vudata")));
extern u32 vu1_map_end __attribute__((section(".vudata")));

#define MAP_VTYPE (GU_TEXTURE_16BIT | GU_COLOR_8888 | GU_VERTEX_16BIT | GU_INDEX_16BIT)
#define VU_MAX_TRIS 33 // per VU1 buffer (see the memory map in vu1_map.vsm)
#define VU_IN_ADDR 308
#define VU_CONSTS 10

extern u32 vu1_lit_start __attribute__((section(".vudata")));
extern u32 vu1_lit_end __attribute__((section(".vudata")));
#define VU_LIT_ADDR 256 // vu1_lit.vsm sits after vu1_map.vsm in VU1 micro memory (in 8-byte units)
#define LIT_VTYPE (GU_TEXTURE_32BITF | GU_NORMAL_32BITF | GU_VERTEX_32BITF | GU_INDEX_16BIT)
#define LIT_CONSTS 15
#define LIT_IN_ADDR 313

static int g_vu_enabled = 1; // gu_vu1(0) falls back to the EE for everything (debugging)
static float g_hint[6];
static int g_hint_on; // 1: g_hint is in world space (map batches), 2: in the model's space (props, NPCs)

void gu_hint_bounds(const float mins[3], const float maxs[3]) {
    memcpy(g_hint, mins, 12);
    memcpy(g_hint + 3, maxs, 12);
    g_hint_on = 1;
}

void gu_hint_bounds_model(const float mins[3], const float maxs[3]) {
    memcpy(g_hint, mins, 12);
    memcpy(g_hint + 3, maxs, 12);
    g_hint_on = 2;
}

void gu_vu1(int on) { g_vu_enabled = on; }

// Is the hinted box wholly in front of the near plane and inside the guard band? mvp takes the box's
// space (world for map batches, the model's for props and NPCs) to clip space.
static int hint_box_safe(const ScePspFMatrix4 *mvp) {
    const float *m = (const float *)mvp;
    for (int k = 0; k < 8; k++) {
        float px = g_hint[(k & 1) ? 3 : 0], py = g_hint[(k & 2) ? 4 : 1], pz = g_hint[(k & 4) ? 5 : 2];
        float x = px * m[0] + py * m[4] + pz * m[8] + m[12];
        float y = px * m[1] + py * m[5] + pz * m[9] + m[13];
        float w = px * m[3] + py * m[7] + pz * m[11] + m[15];
        float gw = GUARD * 0.95f * w;
        if (w < g_near * 1.05f || x > gw || x < -gw || y > gw || y < -gw) return 0;
    }
    return 1;
}

static int map_box_safe(void) {
    ScePspFMatrix4 vp;
    mat_mul(&vp, &g_mat[GU_VIEW], &g_mat[GU_PROJECTION]);
    return hint_box_safe(&vp);
}

// The model -> GS screen matrix the VU1 programs use (see their headers): x: cx * X + (cx + ofs) * W,
// y: -cy * Y + (cy + ofs) * W, z: the constant numerator of Z = K / w, w: the clip w. pos_scale is
// 1/32768 for the map's 16-bit positions, 1 for float ones.
static void vu_screen_matrix(const Ctx *c, float pos_scale, float *k) {
    const float *a = (const float *)&c->mvp;
    float K = ZMAX * g_near * 0.98f;
    for (int r = 0; r < 4; r++) {
        float s = r < 3 ? pos_scale : 1.0f;
        float X = a[r * 4 + 0], Y = a[r * 4 + 1], W = a[r * 4 + 3];
        k[r * 4 + 0] = (g_cx * X + (g_cx + g_ofs_x) * W) * s;
        k[r * 4 + 1] = (-g_cy * Y + (g_cy + g_ofs_y) * W) * s;
        k[r * 4 + 2] = r == 3 ? K : 0.0f;
        k[r * 4 + 3] = W * s;
    }
}

// Lit, textured models (props, NPCs) on VU1 (vu1_lit.vsm): the EE gathers each triangle's three
// 32-byte vertices and VU1 transforms, lights, fogs, culls and kicks them. Same result as xform's
// light 0 + ambient for models whose matrix has a uniform scale.
static void vu_draw_lit(const Ctx *c, int count, const u16 *idx, const unsigned char *verts) {
    float __attribute__((aligned(16))) k[LIT_CONSTS * 4];
    memset(k, 0, sizeof(k));
    vu_screen_matrix(c, 1.0f, k);
    k[16] = G.tsu;
    k[17] = G.tsv;
    k[19] = 2048.0f;
    k[20] = G.tou;
    k[21] = G.tov;
    k[22] = 1.0f;
    if (c->dm.fog) {
        k[24] = G.fog_far * c->fog_k;
        k[25] = -c->fog_k;
    } else {
        k[24] = 1.0f;
    }
    k[26] = 255.0f;
    int ccw_front = G.front_ccw ^ g_gu_cull_flip;
    k[27] = !G.on[GU_CULL_FACE] ? 0.0f : ccw_front ? 1.0f : -1.0f;
    // Colours: material * light / 255, halved for the GS unless the draw is 2x (as convert_color)
    float cs = c->dm.color_mode == 1 ? 1.0f : 0.5f;
    k[28] = c->dm.color_mode == 1 ? 255.0f : 127.0f;
    k[30] = 65536.0f;
    // The light direction in model space: n_world . L = n . (M3 L) / scale, for a uniformly scaled M
    const ScePspFMatrix4 *mm = c->model;
    float rows[3][3] = {{mm->x.x, mm->x.y, mm->x.z}, {mm->y.x, mm->y.y, mm->y.z}, {mm->z.x, mm->z.y, mm->z.z}};
    float sc = sqrtf(rows[0][0] * rows[0][0] + rows[0][1] * rows[0][1] + rows[0][2] * rows[0][2]);
    float inv = sc > 1e-6f ? 1.0f / sc : 0.0f;
    float L[3];
    for (int i = 0; i < 3; i++) {
        L[i] = (rows[i][0] * G.light_dir.x + rows[i][1] * G.light_dir.y + rows[i][2] * G.light_dir.z) * inv;
    }
    k[42] = L[0]; // row 10: (0, 0, Lx, Ly)
    k[43] = L[1];
    k[44] = L[2]; // row 11: (Lz, 0, 0, 0)
    u32 mat = G.material;
    for (int ch = 0; ch < 3; ch++) {
        float m = (float)((mat >> (ch * 8)) & 0xFF) / 255.0f;
        k[48 + ch] = m * (float)c->lit_amb[ch] * cs; // row 12
        k[52 + ch] = m * (float)c->lit_sun[ch] * cs; // row 13
    }
    k[51] = (float)(((mat >> 24) + 1) >> 1);
    u64 prim = P_TRI | c->dm.prim_bits;

    int ntri = count / 3;
    for (int t0 = 0; t0 < ntri; t0 += VU_MAX_TRIS) {
        int nt = ntri - t0 < VU_MAX_TRIS ? ntri - t0 : VU_MAX_TRIS;
        int nv = nt * 3;
        close_run();
        direct_close();
        if (g_p + (LIT_CONSTS + nv * 2 + 4) * 2 > g_pend) pkt_kick();
        u32 *w = (u32 *)g_p;
        w[0] = VIF_STCYCL(1, 1);
        w[1] = VIF_NOP;
        w[2] = VIF_NOP;
        w[3] = VIF_UNPACK(UNPACK_V4_32, LIT_CONSTS, 0, 1, 0);
        g_p += 2;
        // Rows 0-7, then the GIF tag and the count (8, 9), then rows 10-14
        memcpy(g_p, k, 32 * 4);
        g_p += 16;
        *g_p++ = gif_tag(nv, 1, 1, prim, GIF_PACKED, 3);
        *g_p++ = 0x412; // ST, RGBAQ, XYZF2
        *g_p++ = (u64)nt;
        *g_p++ = 0;
        memcpy(g_p, k + 40, 20 * 4);
        g_p += 10;
        // The vertices as they are: 32 bytes, two qwords each
        w = (u32 *)g_p;
        w[0] = VIF_NOP;
        w[1] = VIF_NOP;
        w[2] = VIF_NOP;
        w[3] = VIF_UNPACK(UNPACK_V4_32, nv * 2, LIT_IN_ADDR, 1, 0);
        g_p += 2;
        u32 *dst = (u32 *)g_p;
        const u16 *ix = idx + t0 * 3;
        for (int i = 0; i < nv; i++) {
            const u32 *s = (const u32 *)(verts + (u32)ix[i] * 32);
            dst[0] = s[0];
            dst[1] = s[1];
            dst[2] = s[2];
            dst[3] = s[3];
            dst[4] = s[4];
            dst[5] = s[5];
            dst[6] = s[6];
            dst[7] = s[7];
            dst += 8;
        }
        g_p += nv * 4;
        w = (u32 *)g_p;
        w[0] = VIF_NOP;
        w[1] = VIF_NOP;
        w[2] = VIF_NOP;
        w[3] = VIF_MSCAL(VU_LIT_ADDR);
        g_p += 2;
        g_vu_busy = 1;
    }
    g_prof.tris_out += ntri;
    g_prof.verts += ntri * 3;
    g_prof.vu_lit_tris += ntri;
}

static void vu_draw_map(const Ctx *c, int count, const u16 *idx, const unsigned char *verts) {
    // Model -> GS screen space; position rows get the 1/32768 of the 16-bit format
    float __attribute__((aligned(16))) k[VU_CONSTS * 4];
    vu_screen_matrix(c, 1.0f / 32768.0f, k);
    k[16] = G.tsu / 32768.0f;
    k[17] = G.tsv / 32768.0f;
    k[18] = 0.0f;
    k[19] = 2048.0f;
    k[20] = G.tou;
    k[21] = G.tov;
    k[22] = 1.0f;
    k[23] = 0.5f;
    if (c->dm.fog) {
        k[24] = G.fog_far * c->fog_k;
        k[25] = -c->fog_k;
    } else {
        k[24] = 1.0f;
        k[25] = 0.0f;
    }
    k[26] = 255.0f;
    int ccw_front = G.front_ccw ^ g_gu_cull_flip;
    k[27] = !G.on[GU_CULL_FACE] ? 0.0f : ccw_front ? 1.0f : -1.0f;
    k[28] = 1.0f / 256.0f;
    k[29] = 256.0f;
    k[30] = 65536.0f;
    k[31] = c->dm.color_mode == 1 ? 1.0f : 0.5f;
    u64 prim = P_TRI | c->dm.prim_bits;

    int ntri = count / 3;
    for (int t0 = 0; t0 < ntri; t0 += VU_MAX_TRIS) {
        int nt = ntri - t0 < VU_MAX_TRIS ? ntri - t0 : VU_MAX_TRIS;
        int nv = nt * 3;
        close_run();
        direct_close();
        if (g_p + (VU_CONSTS + nv + 4) * 2 > g_pend) pkt_kick();
        // Constants (with this chunk's GIF tag and triangle count) into the buffer's start
        u32 *w = (u32 *)g_p;
        w[0] = VIF_STCYCL(1, 1);
        w[1] = VIF_NOP;
        w[2] = VIF_NOP;
        w[3] = VIF_UNPACK(UNPACK_V4_32, VU_CONSTS, 0, 1, 0);
        g_p += 2;
        memcpy(g_p, k, 32 * 4);
        g_p += 16;
        *g_p++ = gif_tag(nv, 1, 1, prim, GIF_PACKED, 3);
        *g_p++ = 0x412; // ST, RGBAQ, XYZF2
        *g_p++ = (u64)nt;
        *g_p++ = 0;
        // Each triangle's three vertices, raw; UNPACK V4-16 sign-extends them into two qwords each
        w = (u32 *)g_p;
        w[0] = VIF_NOP;
        w[1] = VIF_NOP;
        w[2] = VIF_NOP;
        w[3] = VIF_UNPACK(UNPACK_V4_16, nv * 2, VU_IN_ADDR, 1, 0);
        g_p += 2;
        u32 *dst = (u32 *)g_p;
        const u16 *ix = idx + t0 * 3;
        for (int i = 0; i < nv; i++) {
            const u32 *s = (const u32 *)(verts + (u32)ix[i] * 16);
            dst[0] = s[0];
            dst[1] = s[1];
            dst[2] = s[2];
            dst[3] = s[3];
            dst += 4;
        }
        g_p += nv * 2;
        w = (u32 *)g_p;
        w[0] = VIF_NOP;
        w[1] = VIF_NOP;
        w[2] = VIF_NOP;
        w[3] = VIF_MSCAL(0);
        g_p += 2;
        g_vu_busy = 1;
    }
    g_prof.tris_out += ntri;
    g_prof.verts += ntri * 3;
}

// Puts the VU1 microprogram in place and sets up VIF1's double buffering (two 512-qword halves)
static void vu_upload(const u32 *start, const u32 *end, u32 addr) {
    int n = (int)((end - start) / 2); // 64-bit instructions, at most 256 per MPG
    u32 *w = (u32 *)g_p;
    w[0] = VIF_NOP;
    w[1] = VIF_NOP;
    w[2] = VIF_NOP;
    w[3] = VIF_MPG(n & 0xFF, addr); // NUM 0 means 256
    g_p += 2;
    memcpy(g_p, start, (size_t)n * 8);
    g_p += n;
    if (n & 1) *g_p++ = 0; // back to a qword boundary: two VIF NOP codes
}

static void vu_init(void) {
    vu_upload(&vu1_map_start, &vu1_map_end, 0);
    vu_upload(&vu1_lit_start, &vu1_lit_end, VU_LIT_ADDR);
    u32 *w = (u32 *)g_p;
    w[0] = VIF_BASE(0);
    w[1] = VIF_OFFSET(512);
    w[2] = VIF_STCYCL(1, 1);
    w[3] = VIF_NOP;
    g_p += 2;
    pkt_kick();
    dma_channel_wait(DMA_CHANNEL_VIF1, -1);
}

// --- sceGuDrawArray -------------------------------------------------------------------------

static TV g_tmp[3];

static inline const TV *fetch(const Ctx *c, const unsigned char *verts, int vi, int lo, int cached, int slot) {
    if (cached) return &g_tv[vi - lo];
    xform(c, verts + vi * c->fmt.size, &g_tmp[slot]);
    return &g_tmp[slot];
}

static void draw(int prim, int vtype, int count, const void *indices, const void *vertices) {
    if (count <= 0 || !vertices) return;
    Ctx c;
    memset(&c, 0, sizeof(c));
    vfmt_parse(vtype, &c.fmt);
    if (!c.fmt.pos_t) return;
    c.dm.is2d = (vtype & GU_TRANSFORM_2D) != 0;
    apply_state(&c.dm);
    const unsigned char *verts = vertices;

    if (c.dm.is2d) {
        draw_2d(&c, prim, count, (vtype & GU_INDEX_BITS) ? indices : NULL, verts);
        return;
    }

    ScePspFMatrix4 mv;
    mat_mul(&mv, &g_mat[GU_MODEL], &g_mat[GU_VIEW]);
    mat_mul(&c.mvp, &mv, &g_mat[GU_PROJECTION]);
    c.model = &g_mat[GU_MODEL];
    if (c.dm.fog) c.fog_k = 1.0f / (G.fog_far - G.fog_near);
    // Not the sky (drawn without depth test) and not lines (beams, ropes)
    c.flash = g_flash.on && G.on[GU_DEPTH_TEST] && prim >= GU_TRIANGLES;
    c.flash_gain = G.on[GU_FRAGMENT_2X] ? 120.0f : 230.0f;
    if (c.dm.lighting) {
        for (int k = 0; k < 3; k++) {
            c.lit_amb[k] = (G.ambient >> (k * 8)) & 0xFF;
            c.lit_sun[k] = G.on[GU_LIGHT0] ? (G.light_color >> (k * 8)) & 0xFF : 0;
        }
    }

    const u16 *idx = (vtype & GU_INDEX_BITS) ? indices : NULL;
    // Map batches that need no clipping go to VU1
    int hinted = g_hint_on;
    g_hint_on = 0;
    if (g_vu_enabled && hinted && prim == GU_TRIANGLES && idx && (vtype & ~GU_TRANSFORM_2D) == MAP_VTYPE &&
        c.dm.textured && !c.dm.lighting && !c.flash && hinted == 1 && map_box_safe()) {
        g_prof.tris_in += count / 3;
        vu_draw_map(&c, count, idx, verts);
        return;
    }
    // Props and NPCs (lit, textured, float vertices) whose model-space box needs no clipping
    if (g_vu_enabled && hinted == 2 && prim == GU_TRIANGLES && idx && (vtype & ~GU_TRANSFORM_2D) == LIT_VTYPE &&
        c.dm.textured && c.dm.lighting && c.dm.color_mode <= 1 && !c.flash && hint_box_safe(&c.mvp)) {
        g_prof.tris_in += count / 3;
        vu_draw_lit(&c, count, idx, verts);
        return;
    }
    int lo = 0, hi = count - 1;
    if (idx) {
        lo = 65535;
        hi = 0;
        for (int i = 0; i < count; i++) {
            if (idx[i] < lo) lo = idx[i];
            if (idx[i] > hi) hi = idx[i];
        }
    }
    int cached = hi - lo + 1 <= TV_CACHE;
    if (cached) {
        for (int v = lo; v <= hi; v++) xform(&c, verts + v * c.fmt.size, &g_tv[v - lo]);
        g_prof.verts += hi - lo + 1;
    }
    if (prim == GU_TRIANGLES) g_prof.tris_in += count / 3;
#define VI(i) (idx ? idx[i] : (i))
    int cull = G.on[GU_CULL_FACE];
    switch (prim) {
    case GU_TRIANGLES:
        for (int i = 0; i + 2 < count; i += 3) {
            const TV *a = fetch(&c, verts, VI(i), lo, cached, 0);
            const TV *b = fetch(&c, verts, VI(i + 1), lo, cached, 1);
            const TV *d = fetch(&c, verts, VI(i + 2), lo, cached, 2);
            emit_tri(&c, a, b, d, cull);
        }
        break;
    case GU_TRIANGLE_STRIP:
        for (int i = 2; i < count; i++) {
            const TV *a = fetch(&c, verts, VI(i - 2), lo, cached, 0);
            const TV *b = fetch(&c, verts, VI(i - 1), lo, cached, 1);
            const TV *d = fetch(&c, verts, VI(i), lo, cached, 2);
            if (i & 1) emit_tri(&c, b, a, d, cull);
            else emit_tri(&c, a, b, d, cull);
        }
        break;
    case GU_TRIANGLE_FAN:
        for (int i = 2; i < count; i++) {
            const TV *a = fetch(&c, verts, VI(0), lo, cached, 0);
            const TV *b = fetch(&c, verts, VI(i - 1), lo, cached, 1);
            const TV *d = fetch(&c, verts, VI(i), lo, cached, 2);
            emit_tri(&c, a, b, d, cull);
        }
        break;
    case GU_LINES:
        for (int i = 0; i + 1 < count; i += 2) {
            const TV *a = fetch(&c, verts, VI(i), lo, cached, 0);
            const TV *b = fetch(&c, verts, VI(i + 1), lo, cached, 1);
            emit_line(&c, a, b);
        }
        break;
    case GU_LINE_STRIP:
        for (int i = 0; i + 1 < count; i++) {
            const TV *a = fetch(&c, verts, VI(i), lo, cached, 0);
            const TV *b = fetch(&c, verts, VI(i + 1), lo, cached, 1);
            emit_line(&c, a, b);
        }
        break;
    default:
        break; // 3D points and sprites aren't used by the engine
    }
#undef VI
}

void sceGuDrawArray(int prim, int vtype, int count, const void *indices, const void *vertices) {
    u64 t0 = GetTimerSystemTime();
    draw(prim, vtype, count, indices, vertices);
    g_prof.draw_ticks += GetTimerSystemTime() - t0;
}

void sceGumDrawArray(int prim, int vtype, int count, const void *indices, const void *vertices) {
    sceGuDrawArray(prim, vtype, count, indices, vertices);
}

// One line of renderer stats for the debug overlay.
void gu_profile_text(char *buf, int len) {
    const GuProf *p = &g_prof_last;
    snprintf(buf, len, "ps2: draw %.1fms  gs wait %.1fms  tris %d->%d (vu1 lit %d)  verts %d  uploads %d (%dKB)",
             (float)p->draw_ticks * 1000.0f / kBUSCLK, (float)p->wait_ticks * 1000.0f / kBUSCLK, p->tris_in,
             p->tris_out, p->vu_lit_tris, p->verts, p->uploads, p->upload_kb);
}

// --- Clear ----------------------------------------------------------------------------------

void sceGuClear(int flags) {
    int color = flags & GU_COLOR_BUFFER_BIT, depth = flags & GU_DEPTH_BUFFER_BIT;
    if (!color && !depth) return;
    close_run();
    set_reg(C_FRAME, (u64)g_fbp_draw | ((u64)(g_fb_w / 64) << 16) | ((u64)PSMCT16S << 24) |
                         ((u64)(color ? 0 : 0xFFFFFFFFu) << 32));
    set_reg(C_ZBUF, (u64)g_zbp | ((u64)PSMZ16S << 24) | ((u64)(depth ? 0 : 1) << 32));
    set_reg(C_TEST, (1ull << 16) | (1ull << 17)); // ZTE on, ZTST always
    u32 c = G.clear_color;
    u64 rgba = (c & 0xFFFFFFu) | (0x80ull << 24) | (0x3F800000ull << 32);
    need(10);
    *g_p++ = gif_tag(4, 1, 0, 0, GIF_PACKED, 1);
    *g_p++ = GIF_REG_AD;
    *g_p++ = P_SPRITE;
    *g_p++ = R_PRIM;
    *g_p++ = rgba;
    *g_p++ = R_RGBAQ;
    *g_p++ = (u64)(u32)(g_ofs_x * 16.0f) | ((u64)(u32)(g_ofs_y * 16.0f) << 16) | ((u64)G.clear_depth << 32);
    *g_p++ = 0x5; // XYZ2
    *g_p++ = (u64)(u32)((g_ofs_x + g_fb_w) * 16.0f) | ((u64)(u32)((g_ofs_y + g_fb_h) * 16.0f) << 16) |
             ((u64)G.clear_depth << 32);
    *g_p++ = 0x5;
    // Restore normal FRAME (colour writes on)
    set_reg(C_FRAME, (u64)g_fbp_draw | ((u64)(g_fb_w / 64) << 16) | ((u64)PSMCT16S << 24));
}

// --- gfx.h ----------------------------------------------------------------------------------

void gfx_init(void) {
    gs = gsKit_init_global();
    gs->PSM = GS_PSM_CT16S;
    gs->PSMZ = GS_PSMZ_16S;
    gs->ZBuffering = GS_SETTING_ON;
    gs->DoubleBuffering = GS_SETTING_ON;
    gs->PrimAlphaEnable = GS_SETTING_OFF;
    dmaKit_init(D_CTRL_RELE_OFF, D_CTRL_MFD_OFF, D_CTRL_STS_UNSPEC, D_CTRL_STD_OFF, D_CTRL_RCYC_8, 1 << DMA_CHANNEL_GIF);
    dmaKit_chan_init(DMA_CHANNEL_GIF);
    gsKit_init_screen(gs);
    gsKit_mode_switch(gs, GS_ONESHOT);
    gsKit_queue_exec(gs);

    dma_channel_initialize(DMA_CHANNEL_GIF, NULL, 0);
    dma_channel_initialize(DMA_CHANNEL_VIF1, NULL, 0);
    for (int i = 0; i < 2; i++) g_pkt[i] = memalign(64, PKT_QWORDS * 16);
    g_pkt_cur = 0;
    g_p = g_pkt[0];
    g_pend = g_p + PKT_QWORDS * 2;
    g_arena = memalign(64, ARENA_BYTES);
    g_unswizzle = memalign(64, UNSWIZZLE_BYTES);
    vu_init();

    g_fb_w = gs->Width;
    g_fb_h = gs->Height;
    g_cx = g_fb_w * 0.5f;
    g_cy = g_fb_h * 0.5f;
    g_sx2d = (float)g_fb_w / (float)SCR_W;
    g_sy2d = (float)g_fb_h / (float)SCR_H;
    g_ofs_x = 2048.0f - g_fb_w * 0.5f;
    g_ofs_y = 2048.0f - g_fb_h * 0.5f;
    g_zbp = gs->ZBuffer / PAGE_BYTES;

    g_clut_base = VRAM_BYTES - CLUT_SLOTS * 1024;
    g_vram_base = (gs->CurrentPointer + PAGE_BYTES - 1) & ~(PAGE_BYTES - 1);
    g_vram_end = g_clut_base;
    gu_texture_cache_invalidate();

    // Defaults matching the PSP's
    G.alpha_func = GU_GREATER;
    G.tsu = G.tsv = 1.0f;
    G.material = 0xFFFFFFFF;
    G.on[GU_DEPTH_TEST] = 1;
    for (int i = 0; i < 4; i++) mat_identity(&g_mat[i]);
}

void gfx_shutdown(void) {}

unsigned int gfx_vram_free_offset(void) { return 0; }

void gfx_begin_frame(unsigned int clear_abgr) {
    g_frame++;
    g_prof_last = g_prof;
    memset(&g_prof, 0, sizeof(g_prof));
    g_arena_used = 0;
    g_fbp_draw = gs->ScreenBuffer[gs->ActiveBuffer & 1] / PAGE_BYTES;
    invalidate_regs();

    // Context 1 setup for this frame
    ad(R_XYOFFSET, (u64)(u32)(g_ofs_x * 16.0f) | ((u64)(u32)(g_ofs_y * 16.0f) << 32));
    ad(R_SCISSOR, (u64)(g_fb_w - 1) << 16 | ((u64)(g_fb_h - 1) << 48));
    ad(R_PRMODECONT, 1);
    ad(R_COLCLAMP, 1);
    ad(R_DTHE, 1);
    // 4x4 ordered dither (-4..3), as the PSP version used
    static const int dm[4][4] = {{-4, 0, -3, 1}, {2, -2, 3, -1}, {-3, 1, -4, 0}, {3, -1, 2, -2}};
    u64 dimx = 0;
    for (int r = 0; r < 4; r++)
        for (int k = 0; k < 4; k++) dimx |= (u64)(dm[r][k] & 7) << (r * 16 + k * 4);
    ad(R_DIMX, dimx);
    ad(R_TEXA, (0x80ull) | (0x80ull << 32));
    ad(R_FBA, 0);
    ad(R_PABE, 0);

    G.clear_color = clear_abgr;
    G.clear_depth = 0;
    sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
}

void gfx_end_frame(void) {
    close_run();
    GS_CSR_REG = CSR_FINISH; // clear any old FINISH event
    ad(R_FINISH, 0);
    pkt_kick();
    u64 t0 = GetTimerSystemTime();
    dma_channel_wait(DMA_CHANNEL_VIF1, -1);
    while (!(GS_CSR_REG & CSR_FINISH)) {
    }
    g_prof.wait_ticks += GetTimerSystemTime() - t0;
}

void gfx_present(int vsync) {
    (void)vsync;
    gsKit_sync_flip(gs);
    gsKit_queue_exec(gs);
}

void gfx_set_fog(float near_dist, float far_dist, unsigned int abgr) {
    if (far_dist <= near_dist) {
        G.on[GU_FOG] = 0;
        return;
    }
    sceGuFog(near_dist, far_dist, abgr);
    G.on[GU_FOG] = 1;
}

int gfx_width(void) { return g_fb_w; }
int gfx_height(void) { return g_fb_h; }
