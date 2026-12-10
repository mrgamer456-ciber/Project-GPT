// game.cpp - geometria da sala Backrooms com texturas aplicadas nas faces.
// A geometria e desenhada no codigo; DATA/Texturas contem apenas mapas de superficie.
#include <stdio.h>
#include <libpad.h>
#include "common.h"

static GSTEXTURE wallTex, floorTex, ceilingTex, lightTex;
static GSTEXTURE handOffTex, handOnTex;
static bool ready = false;
static bool flashlightOn = false;
static float walkPhase = 0.0f;

static bool load_asset(const char *relative, GSTEXTURE *tex) {
    char path[300];
    make_path(path, sizeof(path), relative);
    return load_bmp(path, tex);
}

// Desenha uma face quadrilateral da geometria usando UVs da textura.
// Vertices seguem a ordem do gsKit: superior/esquerda, superior/direita,
// inferior/esquerda, inferior/direita (ou equivalente para trapezios).
static void textured_face(GSTEXTURE *tex,
                          float x1, float y1, float u1, float v1,
                          float x2, float y2, float u2, float v2,
                          float x3, float y3, float u3, float v3,
                          float x4, float y4, float u4, float v4,
                          u64 tint) {
    gsKit_prim_quad_texture(gs, tex,
        x1, y1, u1, v1,
        x2, y2, u2, v2,
        x3, y3, u3, v3,
        x4, y4, u4, v4,
        2, tint);
}

bool game_init() {
    if (ready) return true;

    // Cada BMP e uma textura de superficie aplicada a uma face da sala.
    if (!load_asset("DATA/Texturas/wall_paper.bmp", &wallTex)) return false;
    if (!load_asset("DATA/Texturas/floor_carpet.bmp", &floorTex)) return false;
    if (!load_asset("DATA/Texturas/ceiling_tile.bmp", &ceilingTex)) return false;
    if (!load_asset("DATA/Texturas/ceiling_light.bmp", &lightTex)) return false;

    // A mao/lanterna e um elemento 2D de primeira pessoa, nao uma textura da sala.
    if (!load_asset("DATA/Player/hand/linternOff.bmp", &handOffTex)) return false;
    if (!load_asset("DATA/Player/hand/linternOn.bmp", &handOnTex)) return false;

    ready = true;
    return true;
}

void game_start() {
    flashlightOn = false;
    walkPhase = 0.0f;
}

bool game_update(const PadState &pad) {
    if (pad.pressed & PAD_L1) flashlightOn = !flashlightOn;
    if (pad.held & (PAD_UP | PAD_DOWN | PAD_LEFT | PAD_RIGHT)) walkPhase += 0.12f;
    if (pad.held & PAD_R1) walkPhase += 0.10f;
    return true;
}

// Modelo da sala em perspectiva: cinco faces (parede esquerda/direita/fundo,
// piso e teto). Os BMPs sao aplicados como mapas UV nas faces, nao desenhados
// como cinco imagens retangulares independentes.
static void draw_room_model(float w, float h) {
    const float cx = w * 0.50f;
    const float horizon = h * 0.43f;
    const float nearLeft = 0.0f;
    const float nearRight = w;
    const float farLeft = cx - w * 0.105f;
    const float farRight = cx + w * 0.105f;
    const float farTop = horizon - h * 0.105f;
    const float farBottom = horizon + h * 0.105f;
    const float uv = (float)wallTex.Width;

    // Parede esquerda: face trapezoidal convergindo para o fundo.
    textured_face(&wallTex,
        nearLeft, 0, 0, 0,
        farLeft, farTop, uv, 0,
        nearLeft, h, 0, uv,
        farLeft, farBottom, uv, uv,
        rgba(0x80, 0x80, 0x80));

    // Parede direita.
    textured_face(&wallTex,
        farRight, farTop, 0, 0,
        nearRight, 0, uv, 0,
        farRight, farBottom, 0, uv,
        nearRight, h, uv, uv,
        rgba(0x80, 0x80, 0x80));

    // Parede do fundo, fechando o corredor.
    textured_face(&wallTex,
        farLeft, farTop, 0, 0,
        farRight, farTop, uv, 0,
        farLeft, farBottom, 0, uv,
        farRight, farBottom, uv, uv,
        rgba(0x80, 0x80, 0x80));

    // Piso em perspectiva: a textura de carpete acompanha a face do chao.
    textured_face(&floorTex,
        nearLeft, h, 0, 0,
        nearRight, h, uv, 0,
        farLeft, farBottom, 0, uv,
        farRight, farBottom, uv, uv,
        rgba(0x80, 0x80, 0x80));

    // Teto em perspectiva.
    textured_face(&ceilingTex,
        nearLeft, 0, 0, 0,
        nearRight, 0, uv, 0,
        farLeft, farTop, 0, uv,
        farRight, farTop, uv, uv,
        rgba(0x80, 0x80, 0x80));

    // Luminaria e um painel aplicado sobre a face do teto.
    const float lampW = w * 0.17f;
    const float lampH = h * 0.075f;
    const float lampX = cx - lampW * 0.5f;
    const float lampY = h * 0.075f;
    textured_face(&lightTex,
        lampX, lampY, 0, 0,
        lampX + lampW, lampY, (float)lightTex.Width, 0,
        lampX - w * 0.035f, lampY + lampH, 0, (float)lightTex.Height,
        lampX + lampW + w * 0.035f, lampY + lampH, (float)lightTex.Width, (float)lightTex.Height,
        rgba(0x80, 0x80, 0x80));
}

void game_draw(int frame) {
    (void)frame;
    if (!ready) return;

    const float w = (float)gs->Width;
    const float h = (float)gs->Height;

    // Pequeno balanço visual enquanto o jogador se desloca.
    float bob = (walkPhase > 0.0f) ? 2.0f : 0.0f;
    draw_room_model(w, h);

    // A mao com lanterna e um overlay separado da geometria do cenario.
    GSTEXTURE *hand = flashlightOn ? &handOnTex : &handOffTex;
    float handW = w * 0.34f;
    float handH = h * 0.52f;
    gsKit_prim_sprite_texture(gs, hand,
        w - handW, h - handH + bob, 0, 0,
        w, h, hand->Width, hand->Height,
        1, rgba(0x80, 0x80, 0x80));

    draw_text_left(18, 18, 0.65f, rgba(0xD0, 0xD0, 0xD0), "BACKROOMS");
    draw_text_left(18, 40, 0.55f, rgba(0xD0, 0xD0, 0xD0),
        flashlightOn ? "L1: LANTERNA LIGADA" : "L1: LANTERNA DESLIGADA");
}
