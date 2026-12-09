#ifndef GAME_H
#define GAME_H

#include "input.h"
#include "gfx.h"

typedef struct {
    int sensitivity;   /* 1..10 */
    int invert, crosshair, hud, beam, fall_damage, god;
} options_t;

extern options_t opts;

#define NUM_BEAMS 7
const char *game_beam_name(int i);
rgb game_beam_colour(int i);

void game_start(int map);
void game_cleanup(void);
void game_update(const input_t *in, float dt);
void game_render(const input_t *in);                  /* begins the frame; caller ends it */
void game_render_view(vec3 eye, float yaw, float pitch);

#endif
