/*
 * In-game: the player, tools, spawn menu and HUD.
 */
#include <tamtypes.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "game.h"
#include "world.h"
#include "maps.h"

#define GRAVITY      15.0f
#define JUMP_SPEED   5.6f
#define WALK_SPEED   4.5f
#define RUN_SPEED    8.0f
#define NOCLIP_SPEED 10.0f
#define LOOK_YAW     2.8f
#define LOOK_PITCH   2.0f
#define EYE_OFFSET   0.7f
#define MAX_HEALTH   100
#define FALL_SAFE    12.0f
#define MAX_NOTES    5
#define MAX_UNDO     256

options_t opts = { 5, 0, 1, 1, 0, 1, 0 };

enum {
    TOOL_PHYSGUN, TOOL_GRAVGUN, TOOL_REMOVER, TOOL_COLOUR,
    TOOL_WELD, TOOL_BALLOON, TOOL_DUPLICATOR, TOOL_DYNAMITE, NUM_TOOLS
};

static const char *tool_names[NUM_TOOLS] = {
    "PHYSICS GUN", "GRAVITY GUN", "REMOVER", "COLOUR", "WELD", "BALLOON", "DUPLICATOR", "DYNAMITE"
};
static const char *tool_short[NUM_TOOLS] = {
    "PHYSGUN", "GRAVGUN", "REMOVER", "COLOUR", "WELD", "BALLOON", "DUPE", "DYNAMITE"
};
static const char *tool_help[NUM_TOOLS][2] = {
    { "R1: GRAB   UP/DOWN: PUSH/PULL", "O: FREEZE / UNFREEZE" },
    { "R1: PUNT PROP", "O: PULL PROP TOWARDS YOU" },
    { "R1: REMOVE PROP", "" },
    { "R1: PAINT PROP", "O: NEXT COLOUR" },
    { "R1: PICK TWO PROPS TO WELD", "O: REMOVE WELDS FROM PROP" },
    { "R1: ATTACH BALLOON", "O: REMOVE BALLOONS" },
    { "R1: COPY PROP", "O: PASTE COPY" },
    { "R1: PLACE DYNAMITE", "O: DETONATE ALL" },
};
static const rgb tool_colours[NUM_TOOLS] = {
    { 0.45f, 0.80f, 1.00f }, { 1.00f, 0.60f, 0.12f }, { 0.95f, 0.30f, 0.30f }, { 1, 1, 1 },
    { 0.90f, 0.90f, 0.35f }, { 0.95f, 0.45f, 0.75f }, { 0.40f, 0.85f, 0.95f }, { 0.85f, 0.20f, 0.12f },
};

static const struct { const char *name; rgb c; } palette[] = {
    { "WHITE",  { 0.92f, 0.92f, 0.92f } },
    { "RED",    { 0.85f, 0.15f, 0.15f } },
    { "ORANGE", { 0.95f, 0.55f, 0.10f } },
    { "YELLOW", { 0.95f, 0.88f, 0.20f } },
    { "GREEN",  { 0.25f, 0.75f, 0.25f } },
    { "BLUE",   { 0.20f, 0.40f, 0.90f } },
    { "PURPLE", { 0.60f, 0.25f, 0.80f } },
    { "BLACK",  { 0.12f, 0.12f, 0.14f } },
};
#define NUM_COLOURS ((int)(sizeof(palette) / sizeof(palette[0])))

static const struct { const char *name; rgb c; } beams[NUM_BEAMS] = {
    { "BLUE",    { 0.45f, 0.80f, 1.00f } },
    { "RED",     { 1.00f, 0.25f, 0.20f } },
    { "GREEN",   { 0.30f, 1.00f, 0.35f } },
    { "PURPLE",  { 0.75f, 0.40f, 1.00f } },
    { "ORANGE",  { 1.00f, 0.60f, 0.15f } },
    { "WHITE",   { 1.00f, 1.00f, 1.00f } },
    { "RAINBOW", { 1.00f, 1.00f, 1.00f } },
};

static const vec3 PLAYER_HALF = { 0.3f, 0.9f, 0.3f };

static struct {
    vec3 pos, vel;
    float yaw, pitch;
    int grounded, noclip, in_water, health, dead;
} pl;

static int map_id;
static int tool = TOOL_PHYSGUN;
static int held = -1;
static float hold_dist;
static int menu_open, menu_tab, menu_sel[3];
static int paint_idx = 1;
static int undo_stack[MAX_UNDO], undo_n;
static int aim_prop = -1;
static float aim_t;
static vec3 aim_point;
static int weld_first = -1, weld_serial;
static int dupe_type = -1, dupe_balloons;
static rgb dupe_colour;
static float gun_kick, bob_phase, bob_amount, game_time;
static float dead_t, hurt_flash, shake, select_t;
static float dt;

static struct { char text[48]; float t; } notes[MAX_NOTES];

/* ---------------------------------------------------------- helpers -- */

static rgb mixc(rgb a, rgb b, float t)
{
    rgb r = { a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t };
    return r;
}

static rgb hue(float h)
{
    rgb c;
    h -= floorf(h);
    c.r = clampf(fabsf(h * 6.0f - 3.0f) - 1.0f, 0.0f, 1.0f);
    c.g = clampf(2.0f - fabsf(h * 6.0f - 2.0f), 0.0f, 1.0f);
    c.b = clampf(2.0f - fabsf(h * 6.0f - 4.0f), 0.0f, 1.0f);
    return c;
}

const char *game_beam_name(int i) { return beams[i].name; }

rgb game_beam_colour(int i)
{
    return i == NUM_BEAMS - 1 ? hue(game_time * 0.4f) : beams[i].c;
}

static vec3 eye_pos(void) { return v3(pl.pos.x, pl.pos.y + EYE_OFFSET, pl.pos.z); }

static vec3 forward(void)
{
    float cp = cosf(pl.pitch);
    return v3(sinf(pl.yaw) * cp, sinf(pl.pitch), cosf(pl.yaw) * cp);
}

static void notify(const char *text)
{
    int i;
    for (i = MAX_NOTES - 1; i > 0; i--)
        notes[i] = notes[i - 1];
    strncpy(notes[0].text, text, sizeof(notes[0].text) - 1);
    notes[0].text[sizeof(notes[0].text) - 1] = 0;
    notes[0].t = 4.0f;
}

static void release_held(void)
{
    if (held >= 0) {
        props[held].held = 0;
        props[held].vel = v_clamp_len(props[held].vel, 25.0f);
        held = -1;
    }
}

static void respawn(void)
{
    const map_t *m = &maps[map_id];
    pl.pos = m->spawn;
    pl.vel = v3(0, 0, 0);
    pl.yaw = m->spawn_yaw;
    pl.pitch = 0.0f;
    pl.health = MAX_HEALTH;
    pl.dead = 0;
    pl.grounded = 0;
    hurt_flash = 0.0f;
}

static void damage(int n)
{
    if (opts.god || pl.dead || n <= 0)
        return;
    pl.health -= n;
    hurt_flash = minf(1.0f, hurt_flash + n / 40.0f);
    if (pl.health <= 0) {
        pl.health = 0;
        pl.dead = 1;
        dead_t = 0.0f;
        menu_open = 0;
        release_held();
    }
}

static void push_undo(int serial)
{
    if (undo_n == MAX_UNDO) {
        memmove(undo_stack, undo_stack + 1, sizeof(int) * (MAX_UNDO - 1));
        undo_n--;
    }
    undo_stack[undo_n++] = serial;
}

static void undo(void)
{
    while (undo_n > 0) {
        int serial = undo_stack[--undo_n], i;
        for (i = 0; i < MAX_PROPS; i++) {
            if (props[i].alive && props[i].serial == serial) {
                if (i == held)
                    release_held();
                world_remove(i, 1);
                notify("UNDONE PROP");
                return;
            }
        }
    }
    notify("NOTHING TO UNDO");
}

void game_cleanup(void)
{
    release_held();
    world_clear();
    undo_n = 0;
    weld_first = -1;
    notify("CLEANED UP EVERYTHING");
}

/* Spawn a prop in front of the crosshair, out of whatever we're looking at. */
static int spawn_at_aim(int type)
{
    const prop_def_t *d = &prop_defs[type];
    vec3 eye = eye_pos(), f = forward(), p;
    float t, dist = 6.0f, r = maxf(d->half.x, maxf(d->half.y, d->half.z));
    int hit, i;

    if (world_raycast(eye, f, 12.0f, &t, &hit, -1))
        dist = t;
    dist = maxf(dist - r - 0.1f, 1.0f);
    p = v_add(eye, v_scale(f, dist));
    if (p.y < d->half.y + 0.01f)
        p.y = d->half.y + 0.01f;

    i = world_spawn(type, p);
    if (i < 0) {
        notify("PROP LIMIT REACHED!");
        return -1;
    }
    push_undo(props[i].serial);
    return i;
}

static void set_tool(int t)
{
    if (t == tool)
        return;
    release_held();
    weld_first = -1;
    tool = t;
    select_t = 1.5f;
}

/* ----------------------------------------------------------- update -- */

static void update_player(const input_t *in)
{
    float lx = 0.0f, ly = 0.0f, sy, cy, speed, look = opts.sensitivity * 0.2f, vy;
    vec3 fw, rt, wish;
    int run = (in->held & PAD_L3) != 0, was_grounded;

    if (in->pressed & PAD_SELECT) {
        pl.noclip = !pl.noclip;
        pl.vel = v3(0, 0, 0);
        notify(pl.noclip ? "NOCLIP ON" : "NOCLIP OFF");
    }

    if (!menu_open) {
        pl.yaw += in->rx * LOOK_YAW * look * dt;
        pl.pitch = clampf(pl.pitch - in->ry * (opts.invert ? -1.0f : 1.0f) * LOOK_PITCH * look * dt, -1.5f, 1.5f);
        lx = in->lx;
        ly = in->ly;
    }

    sy = sinf(pl.yaw);
    cy = cosf(pl.yaw);
    fw = v3(sy, 0, cy);
    rt = v3(cy, 0, -sy);

    if (pl.noclip) {
        vec3 m = v_add(v_scale(forward(), -ly), v_scale(rt, lx));
        if (in->held & PAD_R2) m.y += 1.0f;
        if (in->held & PAD_L2) m.y -= 1.0f;
        pl.pos = v_add(pl.pos, v_scale(m, (run ? 2.2f : 1.0f) * NOCLIP_SPEED * dt));
        pl.grounded = 0;
        pl.in_water = 0;
        bob_amount = 0.0f;
        return;
    }

    pl.in_water = world_water_level(pl.pos) != NO_WATER;
    speed = run ? RUN_SPEED : WALK_SPEED;
    wish = v_scale(v_add(v_scale(rt, lx), v_scale(fw, -ly)), speed);
    was_grounded = pl.grounded;

    if (pl.in_water) {
        float k = minf(4.0f * dt, 1.0f);
        pl.vel.x += (wish.x * 0.6f - pl.vel.x) * k;
        pl.vel.z += (wish.z * 0.6f - pl.vel.z) * k;
        pl.vel.y -= GRAVITY * 0.12f * dt;
        pl.vel.y *= maxf(0.0f, 1.0f - 2.5f * dt);
        if (!menu_open && (in->held & PAD_CROSS)) pl.vel.y += 16.0f * dt;
        if (!menu_open && (in->held & PAD_L2))    pl.vel.y -= 10.0f * dt;
        pl.grounded = 1;   /* lets the step-up logic climb out onto ledges */
    } else {
        float k = minf((pl.grounded ? 12.0f : 2.5f) * dt, 1.0f);
        pl.vel.x += (wish.x - pl.vel.x) * k;
        pl.vel.z += (wish.z - pl.vel.z) * k;
        pl.vel.y -= GRAVITY * dt;
        if (pl.grounded && !menu_open && (in->pressed & PAD_CROSS))
            pl.vel.y = JUMP_SPEED;
    }

    vy = pl.vel.y;
    pl.pos = v_add(pl.pos, v_scale(pl.vel, dt));
    world_collide_player(&pl.pos, PLAYER_HALF, &pl.vel, &pl.grounded, held);

    if (!was_grounded && pl.grounded && !pl.in_water && opts.fall_damage && -vy > FALL_SAFE)
        damage((int)((-vy - FALL_SAFE) * 9.0f));

    if (pl.pos.y < -30.0f)
        respawn();

    bob_amount = pl.grounded && !pl.in_water ? sqrtf(pl.vel.x * pl.vel.x + pl.vel.z * pl.vel.z) / RUN_SPEED : 0.0f;
    bob_phase += dt * (run ? 13.0f : 10.0f);
}

static int tab_count(int t) { return t == 0 ? NUM_SPAWN_PROPS : (t == 1 ? NUM_ENTITIES : NUM_TOOLS); }

static void update_menu(const input_t *in)
{
    int n, *sel, col, row, rows, idx;

    menu_open = (in->held & PAD_L1) != 0;
    if (!menu_open)
        return;
    release_held();

    if (in->pressed & PAD_R1)
        menu_tab = (menu_tab + 1) % 3;

    n = tab_count(menu_tab);
    sel = &menu_sel[menu_tab];
    col = *sel % 4;
    row = *sel / 4;
    rows = (n + 3) / 4;
    if (in->pressed & PAD_LEFT)  col = (col + 3) % 4;
    if (in->pressed & PAD_RIGHT) col = (col + 1) % 4;
    if (in->pressed & PAD_UP)    row = (row + rows - 1) % rows;
    if (in->pressed & PAD_DOWN)  row = (row + 1) % rows;
    idx = row * 4 + col;
    *sel = idx < n ? idx : n - 1;

    if (in->pressed & PAD_CROSS) {
        if (menu_tab == 0) {
            spawn_at_aim(*sel);
        } else if (menu_tab == 1) {
            spawn_at_aim(FIRST_ENTITY + *sel);
        } else {
            char buf[48];
            set_tool(*sel);
            snprintf(buf, sizeof(buf), "EQUIPPED %s", tool_names[*sel]);
            notify(buf);
        }
    }
    if (in->pressed & PAD_TRIANGLE)
        game_cleanup();
}

static void update_tools(const input_t *in)
{
    vec3 eye = eye_pos(), f = forward();
    int hit;
    char buf[48];

    if (held >= 0 && !props[held].alive)
        held = -1;
    if (weld_first >= 0 && (!props[weld_first].alive || props[weld_first].serial != weld_serial))
        weld_first = -1;

    if (world_raycast(eye, f, 80.0f, &aim_t, &hit, held)) {
        aim_prop = hit;
        aim_point = v_add(eye, v_scale(f, aim_t));
    } else {
        aim_prop = -1;
        aim_point = v_add(eye, v_scale(f, 80.0f));
    }

    if (menu_open)
        return;

    if (in->pressed & PAD_SQUARE)
        undo();
    if (in->pressed & PAD_TRIANGLE)
        set_tool((tool + 1) % NUM_TOOLS);

    switch (tool) {
    case TOOL_PHYSGUN:
        if ((in->pressed & PAD_R1) && held < 0 && aim_prop >= 0) {
            held = aim_prop;
            props[held].held = 1;
            props[held].frozen = 0;
            hold_dist = v_len(v_sub(props[held].pos, eye));
        }
        if (held >= 0) {
            prop_t *p = &props[held];
            if (!(in->held & PAD_R1)) {
                release_held();
            } else if (in->pressed & PAD_CIRCLE) {
                p->held = 0;
                p->frozen = 1;
                p->vel = v3(0, 0, 0);
                held = -1;
                notify("FROZE PROP");
            } else {
                vec3 target;
                if (in->held & PAD_UP)   hold_dist += 8.0f * dt;
                if (in->held & PAD_DOWN) hold_dist -= 8.0f * dt;
                hold_dist = clampf(hold_dist, 1.5f, 50.0f);
                target = v_add(eye, v_scale(f, hold_dist));
                p->vel = v_clamp_len(v_scale(v_sub(target, p->pos), 14.0f), 40.0f);
            }
        } else if ((in->pressed & PAD_CIRCLE) && aim_prop >= 0 && props[aim_prop].frozen) {
            props[aim_prop].frozen = 0;
            notify("UNFROZE PROP");
        }
        break;

    case TOOL_GRAVGUN:
        if (in->pressed & PAD_R1) {
            gun_kick = 1.0f;
            if (aim_prop >= 0 && aim_t < 15.0f) {
                prop_t *p = &props[aim_prop];
                if (p->frozen) {
                    notify("PROP IS FROZEN");
                } else {
                    p->vel = v_add(p->vel, v_scale(f, 20.0f / maxf(p->mass * 0.5f, 1.0f)));
                    p->vel.y += 2.0f;
                }
            }
        }
        if ((in->pressed & PAD_CIRCLE) && aim_prop >= 0 && aim_t < 25.0f && !props[aim_prop].frozen) {
            prop_t *p = &props[aim_prop];
            p->vel = v_add(v_scale(v_norm(v_sub(eye, p->pos)), 9.0f), v3(0, 3.0f, 0));
            gun_kick = 0.5f;
        }
        break;

    case TOOL_REMOVER:
        if (in->pressed & PAD_R1) {
            gun_kick = 1.0f;
            if (aim_prop >= 0)
                world_remove(aim_prop, 1);
        }
        break;

    case TOOL_COLOUR:
        if (in->pressed & PAD_R1) {
            gun_kick = 1.0f;
            if (aim_prop >= 0)
                props[aim_prop].color = palette[paint_idx].c;
        }
        if (in->pressed & PAD_CIRCLE) {
            paint_idx = (paint_idx + 1) % NUM_COLOURS;
            snprintf(buf, sizeof(buf), "COLOUR: %s", palette[paint_idx].name);
            notify(buf);
        }
        break;

    case TOOL_WELD:
        if ((in->pressed & PAD_R1) && aim_prop >= 0) {
            gun_kick = 1.0f;
            if (weld_first < 0) {
                weld_first = aim_prop;
                weld_serial = props[aim_prop].serial;
                notify("NOW PICK THE SECOND PROP");
            } else if (aim_prop != weld_first) {
                notify(world_weld(weld_first, aim_prop) ? "WELDED" : "CAN'T WELD THAT");
                weld_first = -1;
            }
        }
        if ((in->pressed & PAD_CIRCLE) && aim_prop >= 0) {
            snprintf(buf, sizeof(buf), "REMOVED %d WELD(S)", world_unweld(aim_prop));
            notify(buf);
            weld_first = -1;
        }
        break;

    case TOOL_BALLOON:
        if ((in->pressed & PAD_R1) && aim_prop >= 0) {
            gun_kick = 1.0f;
            if (props[aim_prop].balloons < MAX_BALLOONS)
                props[aim_prop].balloons++;
            else
                notify("TOO MANY BALLOONS");
        }
        if ((in->pressed & PAD_CIRCLE) && aim_prop >= 0 && props[aim_prop].balloons) {
            props[aim_prop].balloons = 0;
            notify("REMOVED BALLOONS");
        }
        break;

    case TOOL_DUPLICATOR:
        if ((in->pressed & PAD_R1) && aim_prop >= 0) {
            prop_t *p = &props[aim_prop];
            gun_kick = 1.0f;
            dupe_type = p->type;
            dupe_colour = p->color;
            dupe_balloons = p->balloons;
            snprintf(buf, sizeof(buf), "COPIED %s", prop_defs[p->type].name);
            notify(buf);
        }
        if (in->pressed & PAD_CIRCLE) {
            if (dupe_type < 0) {
                notify("NOTHING COPIED YET");
            } else {
                int i = spawn_at_aim(dupe_type);
                gun_kick = 1.0f;
                if (i >= 0) {
                    props[i].color = dupe_colour;
                    props[i].balloons = dupe_balloons;
                }
            }
        }
        break;

    case TOOL_DYNAMITE:
        if (in->pressed & PAD_R1) {
            gun_kick = 1.0f;
            spawn_at_aim(DEF_DYNAMITE);
        }
        if (in->pressed & PAD_CIRCLE) {
            int i, n = 0;
            for (i = 0; i < MAX_PROPS; i++) {
                prop_t *p = &props[i];
                if (p->alive && p->kind == KIND_DYNAMITE && !p->armed) {
                    p->armed = 1;
                    p->fuse = 0.6f + 0.1f * n++;
                }
            }
            notify(n ? "DETONATING!" : "NO DYNAMITE PLACED");
        }
        break;
    }
}

static void process_booms(void)
{
    boom_t b;
    while (world_pop_boom(&b)) {
        vec3 d = v_sub(pl.pos, b.pos);
        float dist = v_len(d);
        if (dist < b.radius) {
            float k = 1.0f - dist / b.radius;
            damage((int)(100.0f * k));
            if (!pl.noclip)
                pl.vel = v_add(pl.vel, v_add(v_scale(v_norm(d), 14.0f * k), v3(0, 4.0f * k, 0)));
        }
        shake = maxf(shake, clampf(1.3f - dist / (b.radius * 3.0f), 0.0f, 1.0f));
    }
}

static void pickups(void)
{
    int i;
    for (i = 0; i < MAX_PROPS; i++) {
        prop_t *p = &props[i];
        if (!p->alive || p->kind != KIND_HEALTH || pl.health >= MAX_HEALTH)
            continue;
        if (fabsf(p->pos.x - pl.pos.x) < p->half.x + PLAYER_HALF.x + 0.2f &&
            fabsf(p->pos.y - pl.pos.y) < p->half.y + PLAYER_HALF.y + 0.2f &&
            fabsf(p->pos.z - pl.pos.z) < p->half.z + PLAYER_HALF.z + 0.2f) {
            pl.health = pl.health + 25 > MAX_HEALTH ? MAX_HEALTH : pl.health + 25;
            if (i == held)
                release_held();
            world_remove(i, 1);
            notify("+25 HEALTH");
        }
    }
}

void game_start(int map)
{
    map_id = map;
    map_load(map);
    respawn();
    pl.noclip = 0;
    held = -1;
    undo_n = 0;
    weld_first = -1;
    menu_open = 0;
    shake = 0.0f;
    memset(notes, 0, sizeof(notes));
    notify("HOLD L1 FOR THE SPAWN MENU");
    notify("PRESS START FOR THE MENU");
}

void game_update(const input_t *in, float frame_dt)
{
    int i;

    dt = frame_dt;
    game_time += dt;

    if (pl.dead) {
        dead_t += dt;
        if (dead_t > 1.5f && (in->pressed & (PAD_CROSS | PAD_R1)))
            respawn();
    } else {
        update_menu(in);
        update_player(in);
        update_tools(in);
    }

    world_step(dt);
    process_booms();
    if (!pl.dead)
        pickups();

    gun_kick = maxf(0.0f, gun_kick - dt * 5.0f);
    hurt_flash = maxf(0.0f, hurt_flash - dt * 1.5f);
    shake = maxf(0.0f, shake - dt * 1.8f);
    select_t -= dt;
    for (i = 0; i < MAX_NOTES; i++)
        notes[i].t -= dt;
}

/* ------------------------------------------------------------- HUD -- */

static rgb tool_glow(void)
{
    if (tool == TOOL_PHYSGUN) return game_beam_colour(opts.beam);
    if (tool == TOOL_COLOUR)  return palette[paint_idx].c;
    return tool_colours[tool];
}

static void weapon_offset(float *ox, float *oy)
{
    *ox = sinf(bob_phase) * 6.0f * bob_amount;
    *oy = fabsf(cosf(bob_phase)) * 5.0f * bob_amount + gun_kick * 14.0f;
}

static void draw_beam(const input_t *in)
{
    static const rgb white = { 1, 1, 1 };
    float ox, oy, sx, sy;
    vec3 target;
    rgb c;

    if (tool != TOOL_PHYSGUN || menu_open)
        return;
    if (held >= 0)
        target = props[held].pos;
    else if (in->held & PAD_R1)
        target = aim_point;
    else
        return;
    if (!gfx_project(target, &sx, &sy))
        return;

    weapon_offset(&ox, &oy);
    c = game_beam_colour(opts.beam);
    gfx_line(466 + ox, 322 + oy, sx, sy, 7, 2, gfx_rgb(mixc(c, white, 0.5f), 0x80), gfx_rgb(c, 0x50));
    gfx_line(466 + ox, 322 + oy, sx, sy, 3, 1, gfx_rgba(255, 255, 255, 0x80), gfx_rgb(c, 0x80));
    gfx_rect(sx - 3, sy - 3, sx + 3, sy + 3, gfx_rgb(mixc(c, white, 0.5f), 0x80));
}

static void draw_weapon(void)
{
    float ox, oy;
    int toolgun = tool != TOOL_PHYSGUN && tool != TOOL_GRAVGUN;
    u64 body = toolgun ? gfx_rgba(90, 92, 98, 0x80) : gfx_rgba(48, 50, 56, 0x80);
    u64 barrel = toolgun ? gfx_rgba(130, 132, 140, 0x80) : gfx_rgba(78, 82, 90, 0x80);
    u64 glow = gfx_rgb(tool_glow(), 0x80);

    weapon_offset(&ox, &oy);
    gfx_quad(500 + ox, 448 + oy, 610 + ox, 448 + oy, 560 + ox, 370 + oy, 505 + ox, 380 + oy, body);
    gfx_quad(505 + ox, 382 + oy, 545 + ox, 375 + oy, 478 + ox, 320 + oy, 462 + ox, 330 + oy, barrel);
    gfx_line(528 + ox, 384 + oy, 470 + ox, 326 + oy, 6, 3, glow, glow);
    if (toolgun) {   /* the toolgun's little screen */
        gfx_quad(540 + ox, 400 + oy, 580 + ox, 396 + oy, 585 + ox, 425 + oy, 545 + ox, 430 + oy, gfx_rgba(20, 22, 26, 0x80));
        gfx_rect(548 + ox, 405 + oy, 576 + ox, 420 + oy, glow);
    }
    gfx_rect(461 + ox, 317 + oy, 471 + ox, 327 + oy, glow);
}

static void draw_crosshair(void)
{
    u64 c = gfx_rgba(255, 255, 255, 0x70);
    gfx_rect(319, 214, 321, 220, c);
    gfx_rect(319, 228, 321, 234, c);
    gfx_rect(310, 223, 316, 225, c);
    gfx_rect(324, 223, 330, 225, c);
}

static void draw_health(void)
{
    char buf[8];
    u64 c = pl.health > 25 ? gfx_rgba(255, 220, 40, 0x80) : gfx_rgba(255, 60, 40, 0x80);
    snprintf(buf, sizeof(buf), "%d", pl.health);
    gfx_rect(16, 386, 150, 432, gfx_rgba(0, 0, 0, 0x50));
    gfx_text(26, 414, 1, "HEALTH", c);
    gfx_text(72, 396, 4, buf, c);
}

static void draw_tool_panel(void)
{
    rgb g = tool_glow();
    gfx_rect(16, 16, 280, 74, gfx_rgba(0, 0, 0, 0x50));
    gfx_rect(16, 16, 20, 74, gfx_rgb(g, 0x80));
    gfx_text_shadow(28, 22, 2, tool_names[tool], gfx_rgba(255, 255, 255, 0x80));
    gfx_text(28, 44, 1, tool_help[tool][0], gfx_rgba(220, 220, 220, 0x80));
    gfx_text(28, 56, 1, tool_help[tool][1], gfx_rgba(220, 220, 220, 0x80));
    if (tool == TOOL_COLOUR) {
        gfx_rect(250, 26, 270, 46, gfx_rgb(palette[paint_idx].c, 0x80));
        gfx_frame(250, 26, 270, 46, 1, gfx_rgba(255, 255, 255, 0x80));
    }
}

/* HL2-style weapon slots, shown briefly after switching. */
static void draw_selector(void)
{
    float a = minf(select_t / 0.3f, 1.0f), x0 = (640 - (NUM_TOOLS * 74 - 2)) * 0.5f;
    int i;
    for (i = 0; i < NUM_TOOLS; i++) {
        float x = x0 + i * 74;
        int sel = i == tool;
        char num[4];
        float h = sel ? 52 : 34;
        gfx_rect(x, 16, x + 72, 16 + h, gfx_rgba(0, 0, 0, (int)((sel ? 0x60 : 0x40) * a)));
        if (sel)
            gfx_frame(x, 16, x + 72, 16 + h, 2, gfx_rgba(255, 220, 40, (int)(0x80 * a)));
        snprintf(num, sizeof(num), "%d", i + 1);
        gfx_text(x + 4, 20, 1, num, gfx_rgba(255, 220, 40, (int)(0x80 * a)));
        gfx_text(x + 36 - gfx_text_width(tool_short[i], 1) / 2, sel ? 46 : 32, 1, tool_short[i],
                 sel ? gfx_rgba(255, 220, 40, (int)(0x80 * a)) : gfx_rgba(200, 200, 200, (int)(0x70 * a)));
        if (sel)
            gfx_rect(x + 20, 30, x + 52, 40, gfx_rgb(tool_colours[i], (int)(0x80 * a)));
    }
}

static void draw_status(void)
{
    char buf[32];
    float y = 20;
    snprintf(buf, sizeof(buf), "PROPS %d/%d", world_count(), MAX_PROPS);
    gfx_text_shadow(624 - gfx_text_width(buf, 1), y, 1, buf, gfx_rgba(255, 255, 255, 0x80));
    y += 14;
    gfx_text_shadow(624 - gfx_text_width(maps[map_id].name, 1), y, 1, maps[map_id].name, gfx_rgba(170, 170, 170, 0x80));
    if (pl.noclip) {
        y += 14;
        gfx_text_shadow(624 - gfx_text_width("NOCLIP", 1), y, 1, "NOCLIP", gfx_rgba(120, 200, 255, 0x80));
    }
    if (opts.god) {
        y += 14;
        gfx_text_shadow(624 - gfx_text_width("GOD MODE", 1), y, 1, "GOD MODE", gfx_rgba(255, 220, 40, 0x80));
    }
}

static void draw_notes(void)
{
    int i;
    for (i = 0; i < MAX_NOTES; i++) {
        float a, y, w, x;
        if (notes[i].t <= 0.0f)
            continue;
        a = minf(notes[i].t / 0.5f, 1.0f);
        y = 300 - i * 24;
        w = gfx_text_width(notes[i].text, 1) + 28;
        x = 630 - w;
        gfx_rect(x, y, 630, y + 19, gfx_rgba(20, 20, 24, (int)(0x60 * a)));
        gfx_rect(x, y, x + 4, y + 19, gfx_rgba(60, 140, 230, (int)(0x80 * a)));
        gfx_text(x + 14, y + 6, 1, notes[i].text, gfx_rgba(255, 255, 255, (int)(0x80 * a)));
    }
}

static void draw_prop_icon(float cx, float cy, float size, const prop_def_t *d)
{
    float m = maxf(d->half.x, maxf(d->half.y, d->half.z));
    float s = size / m;
    float w = d->half.x * s, h = d->half.y * s, dz = d->half.z * s * 0.5f;
    float x0 = cx - w - dz * 0.5f, y0 = cy - h + dz * 0.5f;
    rgb c = d->color;
    rgb top = { c.r * 1.1f, c.g * 1.1f, c.b * 1.1f };
    rgb side = { c.r * 0.6f, c.g * 0.6f, c.b * 0.6f };
    rgb front = { c.r * 0.82f, c.g * 0.82f, c.b * 0.82f };

    gfx_rect(x0, y0, x0 + 2 * w, y0 + 2 * h, gfx_rgb(front, 0x80));
    gfx_quad(x0, y0, x0 + 2 * w, y0, x0 + 2 * w + dz, y0 - dz, x0 + dz, y0 - dz, gfx_rgb(top, 0x80));
    gfx_quad(x0 + 2 * w, y0, x0 + 2 * w, y0 + 2 * h, x0 + 2 * w + dz, y0 + 2 * h - dz,
             x0 + 2 * w + dz, y0 - dz, gfx_rgb(side, 0x80));
    if (d->kind == KIND_HEALTH) {
        gfx_rect(cx - 2 - dz * 0.5f, y0 + 2, cx + 2 - dz * 0.5f, y0 + 2 * h - 2, gfx_rgba(220, 30, 30, 0x80));
        gfx_rect(cx - 7 - dz * 0.5f, y0 + h - 2, cx + 7 - dz * 0.5f, y0 + h + 2, gfx_rgba(220, 30, 30, 0x80));
    } else if (d->kind == KIND_BARREL) {
        gfx_rect(x0, y0 + h * 0.4f, x0 + 2 * w, y0 + h * 0.65f, gfx_rgba(240, 200, 40, 0x80));
    } else if (d->kind == KIND_ERROR) {
        gfx_rect(x0, y0, x0 + w, y0 + h, gfx_rgba(10, 10, 10, 0x80));
        gfx_rect(x0 + w, y0 + h, x0 + 2 * w, y0 + 2 * h, gfx_rgba(10, 10, 10, 0x80));
    }
}

static void draw_menu(void)
{
    static const char *tabs[3] = { "PROPS", "ENTITIES", "TOOLS" };
    int i, n = tab_count(menu_tab);

    gfx_rect(40, 36, 600, 412, gfx_rgba(25, 26, 30, 0x68));
    gfx_rect(40, 36, 600, 72, gfx_rgba(35, 38, 45, 0x80));
    for (i = 0; i < 3; i++) {
        float x = 50 + i * 120;
        int sel = i == menu_tab;
        gfx_rect(x, 42, x + 112, 72, sel ? gfx_rgba(50, 120, 210, 0x80) : gfx_rgba(55, 58, 66, 0x80));
        gfx_text_shadow(x + 56 - gfx_text_width(tabs[i], 2) / 2, 50, 2, tabs[i],
                        sel ? gfx_rgba(255, 255, 255, 0x80) : gfx_rgba(170, 170, 170, 0x80));
    }

    for (i = 0; i < n; i++) {
        float x = 60 + (i % 4) * 132, y = 84 + (i / 4) * 96;
        int sel = i == menu_sel[menu_tab];
        const char *name;
        gfx_rect(x, y, x + 120, y + 84, sel ? gfx_rgba(80, 90, 110, 0x80) : gfx_rgba(55, 57, 62, 0x80));
        if (menu_tab == 2) {
            name = tool_names[i];
            gfx_rect(x + 40, y + 18, x + 80, y + 50, gfx_rgb(tool_colours[i], 0x80));
            gfx_frame(x + 40, y + 18, x + 80, y + 50, 2, gfx_rgba(20, 20, 24, 0x80));
            if (i == tool)
                gfx_text(x + 4, y + 4, 1, "EQUIPPED", gfx_rgba(255, 220, 40, 0x80));
        } else {
            const prop_def_t *d = &prop_defs[menu_tab == 0 ? i : FIRST_ENTITY + i];
            name = d->name;
            draw_prop_icon(x + 60, y + 36, 20, d);
        }
        if (sel)
            gfx_frame(x - 2, y - 2, x + 122, y + 86, 3, gfx_rgba(90, 170, 255, 0x80));
        gfx_text_shadow(x + 60 - gfx_text_width(name, 1) / 2, y + 70, 1, name, gfx_rgba(255, 255, 255, 0x80));
    }

    gfx_text(56, 394, 1, menu_tab == 2 ? "D-PAD: SELECT   X: EQUIP   R1: NEXT TAB   TRIANGLE: CLEAN UP"
                                       : "D-PAD: SELECT   X: SPAWN   R1: NEXT TAB   TRIANGLE: CLEAN UP",
             gfx_rgba(200, 200, 200, 0x80));
}

static void draw_death(void)
{
    gfx_rect(0, 0, 640, 448, gfx_rgba(120, 0, 0, 0x40));
    gfx_text_shadow(320 - gfx_text_width("YOU DIED", 5) / 2, 180, 5, "YOU DIED", gfx_rgba(255, 60, 50, 0x80));
    if (dead_t > 1.5f)
        gfx_text_shadow(320 - gfx_text_width("PRESS X TO RESPAWN", 2) / 2, 240, 2, "PRESS X TO RESPAWN",
                        gfx_rgba(255, 255, 255, 0x80));
}

static void render_world(vec3 eye, float yaw, float pitch, int highlight, int mark)
{
    gfx_begin_frame(eye, yaw, pitch);
    world_draw(eye, highlight, mark);
    world_draw_water();
}

void game_render_view(vec3 eye, float yaw, float pitch)
{
    render_world(eye, yaw, pitch, -1, -1);
}

void game_render(const input_t *in)
{
    vec3 eye = eye_pos();
    float yaw = pl.yaw, pitch = pl.pitch;
    int highlight = -1, mark = -1;

    if (shake > 0.0f) {
        yaw += (world_rand() - 0.5f) * shake * 0.06f;
        pitch += (world_rand() - 0.5f) * shake * 0.06f;
    }
    if (pl.dead)
        eye.y = pl.pos.y - 0.6f;

    if (tool != TOOL_PHYSGUN && !(tool == TOOL_GRAVGUN && aim_t >= 15.0f))
        highlight = aim_prop;
    if (tool == TOOL_WELD)
        mark = weld_first;

    render_world(eye, yaw, pitch, highlight, mark);

    if (world_water_level(eye) != NO_WATER)
        gfx_rect(0, 0, 640, 448, gfx_rgba(20, 70, 120, 0x40));
    if (hurt_flash > 0.0f)
        gfx_rect(0, 0, 640, 448, gfx_rgba(200, 0, 0, (int)(0x40 * hurt_flash)));

    if (pl.dead) {
        draw_death();
        return;
    }
    if (!opts.hud) {
        if (menu_open)
            draw_menu();
        return;
    }

    draw_beam(in);
    if (!menu_open)
        draw_weapon();
    if (opts.crosshair)
        draw_crosshair();
    draw_health();
    if (select_t > 0.0f)
        draw_selector();
    else
        draw_tool_panel();
    draw_status();
    draw_notes();
    if (menu_open)
        draw_menu();
}
