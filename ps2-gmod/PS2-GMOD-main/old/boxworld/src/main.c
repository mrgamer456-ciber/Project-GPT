/*
 * PS2MOD - a Garry's Mod style sandbox for the PlayStation 2.
 */
#include <tamtypes.h>
#include <math.h>
#include "vec.h"
#include "gfx.h"
#include "input.h"
#include "world.h"
#include "maps.h"
#include "game.h"
#include "ui.h"

#define LOAD_TIME 1.4f

enum { ST_TITLE, ST_LOADING, ST_PLAYING };

/* Slow orbit around gm_construct behind the title menu. */
static void render_title_background(float t)
{
    vec3 centre = v3(4, 2, 2);
    float a = t * 0.08f;
    vec3 eye = v3(centre.x + sinf(a) * 30.0f, 10.0f, centre.z - cosf(a) * 30.0f);
    vec3 d = v_sub(centre, eye);
    game_render_view(eye, atan2f(d.x, d.z), atan2f(d.y, sqrtf(d.x * d.x + d.z * d.z)));
}

int main(int argc, char *argv[])
{
    input_t in;
    int state = ST_TITLE, load_map = 0, act;
    float dt, load_t = 0.0f, title_t = 0.0f;

    (void)argc;
    (void)argv;

    input_init();
    gfx_init();
    dt = gfx_frame_dt();

    map_load(MAP_CONSTRUCT);
    ui_open_title();

    for (;;) {
        input_poll(&in);

        switch (state) {
        case ST_TITLE:
            act = ui_update(&in);
            if (act == UI_START_MAP) {
                load_map = ui_selected_map();
                load_t = 0.0f;
                state = ST_LOADING;
                break;
            }
            world_step(dt);
            title_t += dt;
            render_title_background(title_t);
            ui_draw();
            gfx_end_frame();
            break;

        case ST_LOADING:
            load_t += dt;
            gfx_begin_2d();
            ui_draw_loading(load_map, load_t / LOAD_TIME);
            gfx_end_frame();
            if (load_t >= LOAD_TIME) {
                game_start(load_map);
                state = ST_PLAYING;
            }
            break;

        case ST_PLAYING:
            if (ui_active()) {
                act = ui_update(&in);
                if (act == UI_CLEANUP) {
                    game_cleanup();
                } else if (act == UI_START_MAP) {
                    load_map = ui_selected_map();
                    load_t = 0.0f;
                    state = ST_LOADING;
                    break;
                } else if (act == UI_MAIN_MENU) {
                    map_load(MAP_CONSTRUCT);
                    ui_open_title();
                    state = ST_TITLE;
                    break;
                }
            } else if (in.pressed & PAD_START) {
                ui_open_pause();
            } else {
                game_update(&in, dt);
            }
            game_render(&in);
            if (ui_active())
                ui_draw();
            gfx_end_frame();
            break;
        }
    }
    return 0;
}
