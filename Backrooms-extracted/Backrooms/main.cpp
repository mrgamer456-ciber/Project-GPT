// ============================================================
//  MENU PRINCIPAL PS2  -  PS2SDK + gsKit + libpad + audsrv
//  Fundo : DATA/Menu/menu_bg.bmp
//  Musica: DATA/Menu/Main.wav (WAV PCM suportado pelo audsrv)
//  Botoes: INICIAR / OPCOES / CREDITOS
// ============================================================
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <malloc.h>

#include <tamtypes.h>
#include <kernel.h>
#include <sifrpc.h>
#include <loadfile.h>
#include <sbv_patches.h>

#include <gsKit.h>
#include <dmaKit.h>
#include <gsToolkit.h>
#include <libpad.h>
#include <audsrv.h>
#include "common.h"

// IRX embutidos (gerados pelo Makefile com bin2c)
extern "C" {
    extern unsigned char freesd_irx[];
    extern unsigned int  size_freesd_irx;
    extern unsigned char audsrv_irx[];
    extern unsigned int  size_audsrv_irx;
}

// ------------------------------------------------------------
//  CONFIGURACAO (mude aqui)
// ------------------------------------------------------------
#define GAME_TITLE   "BACKROOMS: UM NAO LUGAR"
#define MUSIC_FILE   "DATA/Menu/Main.wav"
#define BG_FILE      "DATA/Menu/menu_bg.bmp"
#define CHAR_W       14.0f                // largura aprox. de um caractere da fonte (escala 1.0)

// Obs: a fonte da ROM (FONTM) nao tem acentos, por isso o texto na tela
// aparece como "OPCOES" e "CREDITOS".

enum MenuState { ST_MAIN, ST_OPTIONS, ST_CREDITS, ST_LOADING, ST_GAME };

GSGLOBAL  *gs;
GSFONTM   *font;
static GSTEXTURE  bgTex;
static bool       bgLoaded = false;

static char bootDir[256] = "";   // pasta de onde o .elf foi executado

// ------------------------------------------------------------
//  Utilidades
// ------------------------------------------------------------
static void build_boot_dir(int argc, char **argv)
{
    bootDir[0] = 0;
    if (argc < 1 || !argv[0]) return;

    strncpy(bootDir, argv[0], sizeof(bootDir) - 1);
    bootDir[sizeof(bootDir) - 1] = 0;

    // corta o nome do arquivo, mantendo "mass:/pasta/" ou "host:"
    char *slash = strrchr(bootDir, '/');
    char *back  = strrchr(bootDir, '\\');
    if (!slash || (back && back > slash)) slash = back;
    if (slash) { slash[1] = 0; return; }

    char *colon = strrchr(bootDir, ':');
    if (colon) colon[1] = 0; else bootDir[0] = 0;
}

void make_path(char *out, size_t n, const char *rel)
{
    snprintf(out, n, "%s%s", bootDir, rel);
}

static u8 *read_whole_file(const char *path, long *size)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
    long sz = ftell(f);
    if (sz <= 0 || fseek(f, 0, SEEK_SET) != 0) { fclose(f); return NULL; }
    u8 *buf = (u8 *)malloc((size_t)sz);
    if (!buf) { fclose(f); return NULL; }
    if (fread(buf, 1, sz, f) != (size_t)sz) { free(buf); fclose(f); return NULL; }
    fclose(f);
    *size = sz;
    return buf;
}

static inline u32 rd32(const u8 *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((u32)p[3] << 24); }
static inline u16 rd16(const u8 *p) { return p[0] | (p[1] << 8); }

// ------------------------------------------------------------
//  Carregador de BMP -> GSTEXTURE (32 bits)
// ------------------------------------------------------------
bool load_bmp(const char *path, GSTEXTURE *tex)
{
    long size = 0;
    u8 *d = read_whole_file(path, &size);
    if (!d) { printf("BMP: nao achei %s\n", path); return false; }

    if (size < 54 || d[0] != 'B' || d[1] != 'M') {
        printf("BMP: arquivo invalido\n"); free(d); return false;
    }

    u32 dataOff = rd32(d + 10);
    u32 hdrSize = rd32(d + 14);
    s32 w       = (s32)rd32(d + 18);
    s32 rawH    = (s32)rd32(d + 22);
    u16 bpp     = rd16(d + 28);
    u32 comp    = rd32(d + 30);
    u32 colors  = rd32(d + 46);

    bool topDown = rawH < 0;
    if (rawH == 0 || rawH == (s32)0x80000000u) {
        printf("BMP: dimensoes invalidas\\n"); free(d); return false;
    }
    s32 h = topDown ? -rawH : rawH;
    if (w <= 0 || h <= 0 || w > 2048 || h > 2048 || hdrSize < 40 ||
        (u64)14 + hdrSize > (u64)size || dataOff < 14 + hdrSize ||
        dataOff >= (u32)size) {
        printf("BMP: cabecalho/dimensoes invalidas\\n"); free(d); return false;
    }

    if (comp != 0 && !(comp == 3 && bpp == 32)) {
        printf("BMP: compressao nao suportada (salve sem compressao)\n");
        free(d); return false;
    }
    if (bpp != 24 && bpp != 32 && bpp != 8) {
        printf("BMP: %d bpp nao suportado (use 24, 32 ou 8)\n", bpp);
        free(d); return false;
    }

    tex->Width  = w;
    tex->Height = h;
    tex->PSM    = GS_PSM_CT32;
    tex->Filter = GS_FILTER_LINEAR;
    tex->Mem    = (u32 *)memalign(128, gsKit_texture_size_ee(w, h, GS_PSM_CT32));
    if (!tex->Mem) { free(d); return false; }

    const u8 *pal = d + 14 + hdrSize;
    u32 alphaMask = 0;
    if (bpp == 32 && hdrSize >= 56) alphaMask = rd32(d + 14 + 52);
    if (colors == 0) colors = 256;
    if (colors > 256 || (bpp == 8 &&
        ((u64)(14 + hdrSize) + (u64)colors * 4 > dataOff ||
         (u64)(14 + hdrSize) + (u64)colors * 4 > (u64)size))) {
        free(tex->Mem); tex->Mem = NULL; free(d);
        printf("BMP: paleta invalida\\n"); return false;
    }
    size_t stride = (((size_t)w * bpp + 31u) / 32u) * 4u;
    if ((u64)dataOff + (u64)stride * (u64)h > (u64)size) {
        free(tex->Mem); tex->Mem = NULL; free(d);
        printf("BMP: dados incompletos\\n"); return false;
    }

    for (int y = 0; y < h; y++) {
        int srcRow = topDown ? y : (h - 1 - y);          // BMP normal vem de baixo pra cima
        const u8 *src = d + dataOff + (size_t)srcRow * stride;
        u32 *dst = tex->Mem + (size_t)y * w;

        for (int x = 0; x < w; x++) {
            u8 r, g, b, a = 0x80;
            if (bpp == 24) {
                b = src[x*3]; g = src[x*3+1]; r = src[x*3+2];
            } else if (bpp == 32) {
                b = src[x*4]; g = src[x*4+1]; r = src[x*4+2];
                // BMP com mascara alpha: converte 0..255 para 0..128 do GS.
                // Sem mascara alpha, trata o quarto byte como reservado/opaco.
                if (alphaMask) a = (u8)((src[x*4+3] * 128u + 127u) / 255u);
            } else {
                if ((u32)src[x] >= colors) {
                    free(tex->Mem); tex->Mem = NULL; free(d);
                    printf("BMP: indice de paleta invalido\\n"); return false;
                }
                const u8 *c = pal + src[x] * 4;
                b = c[0]; g = c[1]; r = c[2];
            }
            dst[x] = r | (g << 8) | (b << 16) | ((u32)a << 24);
        }
    }
    free(d);

    tex->Vram = gsKit_vram_alloc(gs, gsKit_texture_size(w, h, GS_PSM_CT32), GSKIT_ALLOC_USERBUFFER);
    gsKit_texture_upload(gs, tex);
    free(tex->Mem);           // ja esta na VRAM
    tex->Mem = NULL;
    return true;
}

// ------------------------------------------------------------
//  Musica WAV (streaming via audsrv, com loop)
// ------------------------------------------------------------
#define MUSIC_CHUNK 4096

static FILE *wavFile = NULL;
static long  wavDataStart = 0;
static long  wavDataLeft  = 0;
static bool  musicOk = false;

static void music_start(const char *path)
{
    wavFile = fopen(path, "rb");
    if (!wavFile) { printf("WAV: nao achei %s\n", path); return; }

    u8 hdr[12];
    if (fread(hdr, 1, 12, wavFile) != 12 || memcmp(hdr, "RIFF", 4) || memcmp(hdr + 8, "WAVE", 4)) {
        printf("WAV: invalido\n"); fclose(wavFile); wavFile = NULL; return;
    }

    audsrv_fmt_t fmt;
    memset(&fmt, 0, sizeof(fmt));
    bool gotFmt = false;

    // percorre os chunks ate achar "fmt " e "data"
    for (;;) {
        u8 ch[8];
        if (fread(ch, 1, 8, wavFile) != 8) break;
        u32 csize = rd32(ch + 4);

        if (!memcmp(ch, "fmt ", 4)) {
            u8 f[16];
            if (csize < 16 || fread(f, 1, 16, wavFile) != 16) break;
            u16 tag = rd16(f);
            fmt.channels = rd16(f + 2);
            fmt.freq     = rd32(f + 4);
            fmt.bits     = rd16(f + 14);
            if (tag != 1) { printf("WAV: precisa ser PCM sem compressao\n"); break; }
            gotFmt = true;
            if (csize > 16) fseek(wavFile, csize - 16 + (csize & 1), SEEK_CUR);
            else if (csize & 1) fseek(wavFile, 1, SEEK_CUR);
        }
        else if (!memcmp(ch, "data", 4)) {
            wavDataStart = ftell(wavFile);
            wavDataLeft  = csize;
            break;
        }
        else {
            fseek(wavFile, csize + (csize & 1), SEEK_CUR);
        }
    }

    if (!gotFmt || wavDataStart == 0) {
        printf("WAV: header incompleto\n");
        fclose(wavFile); wavFile = NULL; return;
    }

    if (audsrv_set_format(&fmt) != AUDSRV_ERR_NOERROR) {
        printf("WAV: formato nao suportado (%d Hz, %d bits, %d canais)\n", fmt.freq, fmt.bits, fmt.channels);
        fclose(wavFile); wavFile = NULL; return;
    }
    audsrv_set_volume(MAX_VOLUME);
    musicOk = true;
}

// chame todo frame
static void music_update()
{
    if (!musicOk) return;

    static u8 buf[MUSIC_CHUNK];
    for (int i = 0; i < 8; i++) {
        if (audsrv_available() < MUSIC_CHUNK) break;

        long want = MUSIC_CHUNK;
        if (want > wavDataLeft) want = wavDataLeft;

        long got = want > 0 ? (long)fread(buf, 1, want, wavFile) : 0;
        if (got <= 0) {                           // fim da musica -> volta pro comeco (loop)
            fseek(wavFile, wavDataStart, SEEK_SET);
            wavDataLeft = 0;
            // reabre o contador com o tamanho total
            fseek(wavFile, 0, SEEK_END);
            long total = ftell(wavFile) - wavDataStart;
            fseek(wavFile, wavDataStart, SEEK_SET);
            wavDataLeft = total;
            continue;
        }
        wavDataLeft -= got;
        audsrv_play_audio((char *)buf, (int)got);
    }
}

// ------------------------------------------------------------
//  Video / Pad / Audio init
// ------------------------------------------------------------
static void init_video()
{
    gs = gsKit_init_global();

    dmaKit_init(D_CTRL_RELE_OFF, D_CTRL_MFD_OFF, D_CTRL_STS_UNSPEC,
                D_CTRL_STD_OFF, D_CTRL_RCYC_8, 1 << DMA_CHANNEL_GIF);
    dmaKit_chan_init(DMA_CHANNEL_GIF);

    gs->PrimAlphaEnable = GS_SETTING_ON;
    gs->ZBuffering      = GS_SETTING_OFF;
    gs->DoubleBuffering = GS_SETTING_ON;

    gsKit_init_screen(gs);
    gsKit_mode_switch(gs, GS_ONESHOT);

    font = gsKit_init_fontm();
    gsKit_fontm_upload(gs, font);
    font->Spacing = 0.95f;
}

static void init_modules()
{
    SifInitRpc(0);
    sbv_patch_enable_lmb();
    sbv_patch_disable_prefix_check();

    SifLoadModule("rom0:SIO2MAN", 0, NULL);
    SifLoadModule("rom0:PADMAN", 0, NULL);

    int ret;
    SifExecModuleBuffer(freesd_irx, size_freesd_irx, 0, NULL, &ret);
    SifExecModuleBuffer(audsrv_irx, size_audsrv_irx, 0, NULL, &ret);
}

static char padBuf[256] __attribute__((aligned(64)));
static u32  oldPad = 0;
static u32  heldPad = 0;
static float padLX=0.0f, padLY=0.0f, padRX=0.0f, padRY=0.0f;

static void init_pad()
{
    padInit(0);
    padPortOpen(0, 0, padBuf);
    int st;
    do { st = padGetState(0, 0); } while (st != PAD_STATE_STABLE && st != PAD_STATE_FINDCTP1);
}

// retorna botoes recem-apertados neste frame
static u32 read_pad()
{
    struct padButtonStatus b;
    int st = padGetState(0, 0);
    if (st != PAD_STATE_STABLE && st != PAD_STATE_FINDCTP1) return 0;
    if (!padRead(0, 0, &b)) return 0;

    u32 cur = 0xFFFF ^ b.btns;
    heldPad = cur;
    // Analogs PS2: centro aproximado 128; valores normalizados em -1..1.
    padLX = ((float)b.ljoy_h - 128.0f) / 127.0f;
    padLY = (128.0f - (float)b.ljoy_v) / 127.0f;
    padRX = ((float)b.rjoy_h - 128.0f) / 127.0f;
    padRY = (128.0f - (float)b.rjoy_v) / 127.0f;
    if (fabsf(padLX) < 0.12f) padLX = 0.0f;
    if (fabsf(padLY) < 0.12f) padLY = 0.0f;
    if (fabsf(padRX) < 0.12f) padRX = 0.0f;
    if (fabsf(padRY) < 0.12f) padRY = 0.0f;
    u32 pressed = cur & ~oldPad;
    oldPad = cur;
    return pressed;
}

// ------------------------------------------------------------
//  Desenho
// ------------------------------------------------------------
u64 rgba(int r, int g, int b, int a) { return GS_SETREG_RGBAQ(r, g, b, a, 0x00); }

void draw_text_center(float cy, float scale, u64 color, const char *txt)
{
    float w = strlen(txt) * CHAR_W * scale;
    gsKit_fontm_print_scaled(gs, font, (gs->Width - w) / 2.0f, cy, 3, scale, color, txt);
}

void draw_text_left(float x, float y, float scale, u64 color, const char *txt)
{
    gsKit_fontm_print_scaled(gs, font, x, y, 3, scale, color, txt);
}

static void draw_background()
{
    if (bgLoaded) {
        gsKit_prim_sprite_texture(gs, &bgTex,
            0, 0, 0, 0,
            gs->Width, gs->Height, bgTex.Width, bgTex.Height,
            1, rgba(0x80, 0x80, 0x80));
    } else {
        gsKit_clear(gs, GS_SETREG_RGBAQ(0x10, 0x10, 0x20, 0x00, 0x00));
    }
}

static void draw_dim_panel()
{
    gsKit_prim_sprite(gs, 60, 60, gs->Width - 60, gs->Height - 60, 2, rgba(0, 0, 0, 0x50));
}

static void draw_button(float cy, const char *label, bool selected, int frame)
{
    float bw = 300, bh = 44;
    float x1 = (gs->Width - bw) / 2.0f, x2 = x1 + bw;
    float y1 = cy, y2 = cy + bh;

    if (selected) {
        int pulse = 0x40 + (int)(sinf(frame * 0.12f) * 0x18);
        gsKit_prim_sprite(gs, x1 - 4, y1 - 4, x2 + 4, y2 + 4, 2, rgba(0xFF, 0xFF, 0xFF, 0x60));
        gsKit_prim_sprite(gs, x1, y1, x2, y2, 3, rgba(0xB0, 0x20, 0x20, 0x40 + pulse));
        draw_text_center(y1 + 8, 1.0f, rgba(0x80, 0x80, 0x80), label);
    } else {
        gsKit_prim_sprite(gs, x1, y1, x2, y2, 3, rgba(0x00, 0x00, 0x00, 0x50));
        draw_text_center(y1 + 8, 1.0f, rgba(0x60, 0x60, 0x60), label);
    }
}

// ------------------------------------------------------------
//  MAIN
// ------------------------------------------------------------
int main(int argc, char **argv)
{
    build_boot_dir(argc, argv);

    init_modules();
    init_video();
    init_pad();

    if (audsrv_init() != 0) {
        printf("audsrv_init falhou\n");
    } else {
        char path[300];
        make_path(path, sizeof(path), MUSIC_FILE);
        music_start(path);
    }

    char bgPath[300];
    make_path(bgPath, sizeof(bgPath), BG_FILE);
    bgLoaded = load_bmp(bgPath, &bgTex);

    const char *items[3] = { "INICIAR", "OPCOES", "CREDITOS" };
    int selected = 0;
    MenuState state = ST_MAIN;
    int frame = 0;

    for (;;) {
        u32 pressed = read_pad();
        music_update();

        // Cada estado trata sua propria entrada. O X usado para iniciar
        // nao pode ser interpretado como voltar ao menu no mesmo quadro.
        if (state == ST_GAME) {
            PadState pad = {};
            pad.held = heldPad;
            pad.pressed = pressed;
            pad.lx = padLX; pad.ly = padLY;
            pad.rx = padRX; pad.ry = padRY;
            game_update(pad);
            if (pressed & PAD_CIRCLE) state = ST_MAIN;
        } else if (state == ST_LOADING) {
            if (game_load_step()) {
                game_start();
                state = ST_GAME;
            }
        } else if (state == ST_MAIN) {
            if (pressed & PAD_UP)   selected = (selected + 2) % 3;
            if (pressed & PAD_DOWN) selected = (selected + 1) % 3;
            if (pressed & (PAD_CROSS | PAD_START)) {
                if (selected == 0) { game_load_begin(); state = ST_LOADING; }
                if (selected == 1) state = ST_OPTIONS;
                if (selected == 2) state = ST_CREDITS;
            }
        } else if (state == ST_OPTIONS || state == ST_CREDITS) {
            if (pressed & (PAD_CIRCLE | PAD_CROSS)) state = ST_MAIN;
        }

        // ---------------- desenho ----------------
        gsKit_clear(gs, GS_SETREG_RGBAQ(0, 0, 0, 0, 0));
        if (state != ST_GAME && state != ST_LOADING) draw_background();

        switch (state) {
        case ST_MAIN: {
            draw_text_center(70, 1.5f, rgba(0x80, 0x80, 0x80), GAME_TITLE);
            for (int i = 0; i < 3; i++)
                draw_button(190 + i * 60, items[i], i == selected, frame);
            draw_text_center(gs->Height - 50, 0.7f, rgba(0x70, 0x70, 0x70), "CIMA/BAIXO: ESCOLHER   X: CONFIRMAR");
            break;
        }
        case ST_OPTIONS:
            draw_dim_panel();
            draw_text_center(110, 1.5f, rgba(0x80, 0x80, 0x80), "OPCOES");
            draw_text_center(220, 1.0f, rgba(0x70, 0x70, 0x70), "EM BREVE...");
            draw_text_center(gs->Height - 90, 0.7f, rgba(0x70, 0x70, 0x70), "O: VOLTAR");
            break;

        case ST_CREDITS:
            draw_dim_panel();
            draw_text_center(100, 1.5f, rgba(0x80, 0x80, 0x80), "CREDITOS");
            draw_text_center(170, 0.9f, rgba(0x80, 0x60, 0x60), "CRIACAO DOS C++");
            draw_text_center(195, 1.0f, rgba(0x80, 0x80, 0x80), "CLAUDE");
            draw_text_center(245, 0.9f, rgba(0x80, 0x60, 0x60), "COMPILACAO DO ELF");
            draw_text_center(270, 1.0f, rgba(0x80, 0x80, 0x80), "CHATGPT");
            draw_text_center(320, 0.9f, rgba(0x80, 0x60, 0x60), "DIRETOR DO JOGO");
            draw_text_center(345, 1.0f, rgba(0x80, 0x80, 0x80), "JAKELIMS");
            draw_text_center(gs->Height - 90, 0.7f, rgba(0x70, 0x70, 0x70), "O: VOLTAR");
            break;

        case ST_LOADING: {
            draw_dim_panel();
            draw_text_center(105, 1.45f, rgba(0x80, 0x80, 0x80), "CARREGANDO BACKROOMS");
            draw_text_center(175, 0.85f, rgba(0x80, 0x80, 0x80), game_load_status());
            float barW = 360.0f, barH = 18.0f;
            float bx = (gs->Width - barW) * 0.5f, by = 225.0f;
            gsKit_prim_sprite(gs, bx, by, bx + barW, by + barH, 3, rgba(20, 20, 20, 0x80));
            float progress = game_load_progress();
            if (progress < 0.0f) progress = 0.0f;
            if (progress > 1.0f) progress = 1.0f;
            gsKit_prim_sprite(gs, bx + 2, by + 2, bx + 2 + (barW - 4) * progress, by + barH - 2, 3, rgba(210, 180, 70, 0x80));
            char pct[32];
            snprintf(pct, sizeof(pct), "%d%%", (int)(progress * 100.0f));
            draw_text_center(260, 0.75f, rgba(0x80, 0x80, 0x80), pct);
            draw_text_center(315, 0.60f, rgba(0x60, 0x60, 0x60), "PREPARANDO CENARIO E PERSONAGENS");
            break;
        }
        case ST_GAME:
            game_draw(frame);
            break;
        }

        gsKit_queue_exec(gs);
        gsKit_sync_flip(gs);
        frame++;
    }

    return 0;
}
