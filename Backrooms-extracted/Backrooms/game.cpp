// game.cpp
// Cena temporariamente sem geometria: o codigo original dos modelos 3D
// do Claude ainda nao foi localizado no material extraido.
// DATA/Texturas contem apenas imagens de textura; elas nao criam modelos.
// Quando o codigo original dos modelos estiver disponivel, as texturas serao
// aplicadas nas faces/UVs desses modelos, preservando sua geometria.

#include "common.h"

bool game_init() {
    // Nao carregamos texturas aqui enquanto nao houver modelos para recebe-las.
    return true;
}

void game_start() {
    // A inicializacao da cena original sera ligada quando o codigo for recuperado.
}

bool game_update(const PadState &pad) {
    (void)pad;
    return true;
}

void game_draw(int frame) {
    (void)frame;
    // Nao desenhar uma sala substituta: manter a cena vazia ate recuperar
    // os modelos originais, evitando apresentar geometria inventada como sendo
    // a do projeto do Claude.
    draw_text_center(190, 1.0f, rgba(0xD0, 0xD0, 0xD0), "MODELOS 3D ORIGINAIS PENDENTES");
    draw_text_center(225, 0.7f, rgba(0x90, 0x90, 0x90), "AGUARDANDO CODIGO ORIGINAL");
}
