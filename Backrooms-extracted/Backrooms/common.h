// common.h - tipos e funcoes compartilhadas entre main.cpp (menu) e game.cpp (Backrooms)
#pragma once
#include <stddef.h>
#include <tamtypes.h>
#include <gsKit.h>
#include <gsToolkit.h>

struct PadState {
    u32   held;       // botoes segurando agora
    u32   pressed;    // botoes apertados neste frame (borda de subida)
    float lx, ly;     // analogico esquerdo  (-1..1)  ly: -1 = cima
    float rx, ry;     // analogico direito   (-1..1)
};

extern GSGLOBAL *gs;
extern GSFONTM  *font;

// main.cpp
void make_path(char *out, size_t n, const char *rel);          // bootDir + rel
bool load_bmp(const char *path, GSTEXTURE *tex);               // BMP 8/24/32 -> VRAM
void draw_text_center(float cy, float scale, u64 color, const char *txt);
void draw_text_left(float x, float y, float scale, u64 color, const char *txt);

static inline u64 rgba(int r, int g, int b, int a = 0x80)
{
    return GS_SETREG_RGBAQ(r, g, b, a, 0x00);
}

// game.cpp
bool game_init();                      // carrega texturas / mao. false se faltou algo essencial
void game_start();                     // (re)gera o mapa e posiciona o jogador
bool game_update(const PadState &pad); // false = voltar para o menu
void game_draw(int frame);
