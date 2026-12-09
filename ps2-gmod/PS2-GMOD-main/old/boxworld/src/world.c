/*
 * Props, static map geometry, water, welds, explosions, particles and a small
 * AABB physics solver.
 */
#include <string.h>
#include <math.h>
#include "world.h"

#define GRAVITY       15.0f
#define FRICTION      5.0f
#define MAX_SPEED     30.0f
#define SUBSTEPS      2
#define ITERATIONS    3
#define STEP_HEIGHT   0.45f
#define KILL_Y        -30.0f
#define BALLOON_LIFT  13.0f
#define BARREL_IMPACT 13.0f
#define MAX_BOOMS     8
#define MAX_PARTICLES 96

typedef struct {
    vec3 pos, vel;
    rgb color;
    float life, max_life, size, rise;
} particle_t;

typedef struct { int a, b, active; vec3 off; } weld_t;

prop_t props[MAX_PROPS];
static solid_t solids[MAX_SOLIDS];
static int num_solids;
static water_t waters[MAX_WATER];
static int num_waters;
static weld_t welds[MAX_WELDS];
static particle_t parts[MAX_PARTICLES];
static boom_t booms[MAX_BOOMS];
static int num_booms;
static int next_serial = 1;
static u32 seed = 0x1234567u;
static float floor_ext = 48.0f, floor_tile = 4.0f;
static rgb floor_a, floor_b;

const prop_def_t prop_defs[NUM_PROP_DEFS] = {
    /* name             half                       colour                     dens  buoy  bounce kind */
    { "WOODEN CRATE", { 0.50f, 0.50f, 0.50f }, { 0.62f, 0.42f, 0.22f }, 1.0f, 1.6f, 0.12f, KIND_PROP },
    { "LARGE CRATE",  { 1.00f, 1.00f, 1.00f }, { 0.50f, 0.33f, 0.17f }, 1.0f, 1.6f, 0.12f, KIND_PROP },
    { "PLANK",        { 1.60f, 0.08f, 0.30f }, { 0.80f, 0.64f, 0.42f }, 0.8f, 2.0f, 0.12f, KIND_PROP },
    { "OIL DRUM",     { 0.32f, 0.55f, 0.32f }, { 0.25f, 0.38f, 0.55f }, 1.2f, 1.1f, 0.15f, KIND_PROP },
    { "CONCRETE",     { 0.80f, 0.40f, 0.40f }, { 0.62f, 0.62f, 0.60f }, 3.0f, 0.4f, 0.05f, KIND_PROP },
    { "MELON",        { 0.25f, 0.25f, 0.25f }, { 0.30f, 0.62f, 0.20f }, 1.0f, 1.2f, 0.30f, KIND_PROP },
    { "METAL PANEL",  { 1.00f, 0.08f, 1.00f }, { 0.55f, 0.60f, 0.66f }, 2.5f, 0.5f, 0.10f, KIND_PROP },
    { "AMMO BOX",     { 0.40f, 0.25f, 0.25f }, { 0.42f, 0.45f, 0.25f }, 1.5f, 0.9f, 0.10f, KIND_PROP },
    { "CONTAINER",    { 1.20f, 1.30f, 3.00f }, { 0.72f, 0.30f, 0.15f }, 0.4f, 1.3f, 0.05f, KIND_PROP },
    { "FRIDGE",       { 0.40f, 0.90f, 0.40f }, { 0.88f, 0.88f, 0.86f }, 1.0f, 0.8f, 0.08f, KIND_PROP },
    { "DOOR",         { 0.60f, 1.10f, 0.06f }, { 0.55f, 0.38f, 0.22f }, 1.0f, 1.5f, 0.10f, KIND_PROP },
    { "TYRE",         { 0.45f, 0.15f, 0.45f }, { 0.13f, 0.13f, 0.14f }, 1.2f, 1.4f, 0.50f, KIND_PROP },
    /* entities */
    { "BOUNCY BALL",  { 0.20f, 0.20f, 0.20f }, { 0.95f, 0.30f, 0.30f }, 0.5f, 2.0f, 0.85f, KIND_BALL },
    { "HEALTH KIT",   { 0.30f, 0.12f, 0.22f }, { 0.92f, 0.92f, 0.92f }, 1.0f, 1.2f, 0.10f, KIND_HEALTH },
    { "EXPLOSIVE BARREL", { 0.32f, 0.55f, 0.32f }, { 0.75f, 0.12f, 0.08f }, 1.0f, 1.1f, 0.15f, KIND_BARREL },
    { "ERROR",        { 0.50f, 0.50f, 0.50f }, { 0.80f, 0.00f, 0.80f }, 1.0f, 1.0f, 0.10f, KIND_ERROR },
    /* tool-only */
    { "DYNAMITE",     { 0.06f, 0.22f, 0.06f }, { 0.80f, 0.15f, 0.10f }, 1.0f, 1.5f, 0.10f, KIND_DYNAMITE },
};

static const rgb BRIGHT[] = {
    { 0.95f, 0.25f, 0.25f }, { 0.25f, 0.55f, 0.95f }, { 0.30f, 0.85f, 0.30f },
    { 0.95f, 0.85f, 0.20f }, { 0.85f, 0.35f, 0.90f }, { 0.95f, 0.55f, 0.15f },
};
#define NUM_BRIGHT ((int)(sizeof(BRIGHT) / sizeof(BRIGHT[0])))

static rgb shade(rgb c, float k) { rgb r = { c.r * k, c.g * k, c.b * k }; return r; }
static rgb mix(rgb a, rgb b, float t)
{
    rgb r = { a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t };
    return r;
}

float world_rand(void)
{
    seed = seed * 1664525u + 1013904223u;
    return (seed >> 8) * (1.0f / 16777216.0f);
}

/* ----------------------------------------------------------- map ---- */

void world_reset(void)
{
    memset(props, 0, sizeof(props));
    memset(welds, 0, sizeof(welds));
    memset(parts, 0, sizeof(parts));
    num_solids = num_waters = num_booms = 0;
}

void world_add_solid(float x0, float y0, float z0, float x1, float y1, float z1, rgb c, int visible)
{
    solid_t *s;
    if (num_solids >= MAX_SOLIDS)
        return;
    s = &solids[num_solids++];
    s->mn = v3(x0, y0, z0);
    s->mx = v3(x1, y1, z1);
    s->color = c;
    s->visible = visible;
}

void world_add_water(float x0, float y0, float z0, float x1, float y1, float z1, rgb c)
{
    water_t *w;
    if (num_waters >= MAX_WATER)
        return;
    w = &waters[num_waters++];
    w->mn = v3(x0, y0, z0);
    w->mx = v3(x1, y1, z1);
    w->color = c;
}

void world_set_floor(float extent, float tile, rgb a, rgb b)
{
    floor_ext = extent;
    floor_tile = tile;
    floor_a = a;
    floor_b = b;
    world_add_solid(-extent, -2, -extent, extent, 0, extent, a, 0);
}

/* --------------------------------------------------------- props ---- */

static void rebuild_groups(void)
{
    int i, changed = 1;
    for (i = 0; i < MAX_PROPS; i++)
        props[i].group = i;
    /* Label propagation: every welded cluster ends up sharing its lowest index. */
    while (changed) {
        changed = 0;
        for (i = 0; i < MAX_WELDS; i++) {
            weld_t *w = &welds[i];
            int ga, gb;
            if (!w->active)
                continue;
            ga = props[w->a].group;
            gb = props[w->b].group;
            if (ga != gb) {
                props[w->a].group = props[w->b].group = ga < gb ? ga : gb;
                changed = 1;
            }
        }
    }
}

int world_spawn(int type, vec3 pos)
{
    const prop_def_t *d = &prop_defs[type];
    int i;
    for (i = 0; i < MAX_PROPS; i++) {
        prop_t *p = &props[i];
        if (p->alive)
            continue;
        memset(p, 0, sizeof(*p));
        p->alive = 1;
        p->type = type;
        p->kind = d->kind;
        p->serial = next_serial++;
        p->group = i;
        p->pos = pos;
        p->half = d->half;
        p->color = d->color;
        p->mass = d->density * 8.0f * d->half.x * d->half.y * d->half.z;
        if (p->mass < 0.3f)
            p->mass = 0.3f;
        if (p->kind == KIND_BALL)
            p->color = BRIGHT[p->serial % NUM_BRIGHT];
        return i;
    }
    return -1;
}

void world_remove(int i, int effect)
{
    static const rgb white = { 1, 1, 1 };
    int w, any = 0;
    if (!props[i].alive)
        return;
    if (effect)
        world_burst(props[i].pos, mix(props[i].color, white, 0.5f), 14, 3.0f, 0.6f, 0.12f);
    props[i].alive = 0;
    for (w = 0; w < MAX_WELDS; w++) {
        if (welds[w].active && (welds[w].a == i || welds[w].b == i)) {
            welds[w].active = 0;
            any = 1;
        }
    }
    if (any)
        rebuild_groups();
}

void world_clear(void)
{
    int i;
    for (i = 0; i < MAX_PROPS; i++)
        props[i].alive = 0;
    memset(welds, 0, sizeof(welds));
    rebuild_groups();
}

int world_count(void)
{
    int i, n = 0;
    for (i = 0; i < MAX_PROPS; i++)
        n += props[i].alive;
    return n;
}

int world_weld(int a, int b)
{
    int i, slot = -1;
    if (a == b || !props[a].alive || !props[b].alive)
        return 0;
    for (i = 0; i < MAX_WELDS; i++) {
        weld_t *w = &welds[i];
        if (w->active && ((w->a == a && w->b == b) || (w->a == b && w->b == a)))
            return 0;
        if (!w->active && slot < 0)
            slot = i;
    }
    if (slot < 0)
        return 0;
    welds[slot].a = a;
    welds[slot].b = b;
    welds[slot].off = v_sub(props[b].pos, props[a].pos);
    welds[slot].active = 1;
    rebuild_groups();
    return 1;
}

int world_unweld(int a)
{
    int i, n = 0;
    for (i = 0; i < MAX_WELDS; i++) {
        if (welds[i].active && (welds[i].a == a || welds[i].b == a)) {
            welds[i].active = 0;
            n++;
        }
    }
    rebuild_groups();
    return n;
}

/* ----------------------------------------------------- particles ---- */

static void spawn_particle(vec3 pos, vec3 vel, rgb c, float life, float size, float rise)
{
    int i;
    for (i = 0; i < MAX_PARTICLES; i++) {
        particle_t *p = &parts[i];
        if (p->life > 0.0f)
            continue;
        p->pos = pos;
        p->vel = vel;
        p->color = c;
        p->life = p->max_life = life;
        p->size = size;
        p->rise = rise;
        return;
    }
}

static vec3 rand_dir(void)
{
    return v_norm(v3(world_rand() - 0.5f, world_rand() - 0.5f, world_rand() - 0.5f));
}

void world_burst(vec3 pos, rgb c, int n, float speed, float life, float size)
{
    while (n-- > 0)
        spawn_particle(pos, v_scale(rand_dir(), speed * (0.4f + world_rand() * 0.6f)), c,
                       life * (0.6f + world_rand() * 0.4f), size, -2.0f);
}

void world_explode(vec3 pos, float radius, float power)
{
    static const rgb fire_a = { 1.0f, 0.85f, 0.25f }, fire_b = { 0.95f, 0.35f, 0.05f };
    static const rgb smoke = { 0.30f, 0.30f, 0.32f };
    int i;

    for (i = 0; i < 22; i++)
        spawn_particle(pos, v_scale(rand_dir(), 4.0f + world_rand() * 6.0f),
                       mix(fire_a, fire_b, world_rand()), 0.35f + world_rand() * 0.3f, 0.45f, 3.0f);
    for (i = 0; i < 10; i++)
        spawn_particle(v_add(pos, v_scale(rand_dir(), 0.6f)), v_scale(rand_dir(), 1.5f),
                       shade(smoke, 0.8f + world_rand() * 0.4f), 1.2f + world_rand() * 0.6f, 0.6f, 2.5f);

    for (i = 0; i < MAX_PROPS; i++) {
        prop_t *p = &props[i];
        vec3 d;
        float dist, k;
        if (!p->alive)
            continue;
        d = v_sub(p->pos, pos);
        dist = v_len(d);
        if (dist >= radius)
            continue;
        k = 1.0f - dist / radius;
        /* Chain reactions. */
        if ((p->kind == KIND_BARREL || p->kind == KIND_DYNAMITE) && !p->armed) {
            p->armed = 1;
            p->fuse = 0.12f + 0.25f * (1.0f - k);
        }
        if (!p->frozen && !p->held) {
            p->vel = v_add(p->vel, v_scale(v_norm(v_add(d, v3(0, 0.5f, 0))), power * k / sqrtf(maxf(p->mass, 0.5f))));
            p->vel.y += 4.0f * k;
        }
    }

    if (num_booms < MAX_BOOMS) {
        booms[num_booms].pos = pos;
        booms[num_booms].radius = radius;
        num_booms++;
    }
}

int world_pop_boom(boom_t *out)
{
    if (num_booms == 0)
        return 0;
    *out = booms[--num_booms];
    return 1;
}

/* ------------------------------------------------------- physics ---- */

/* Minimum translation that moves box (p, h) out of box [mn, mx]. */
static int push_out(vec3 p, vec3 h, vec3 mn, vec3 mx, vec3 *out, int *axis)
{
    float nx = (p.x + h.x) - mn.x, px = mx.x - (p.x - h.x);
    float ny = (p.y + h.y) - mn.y, py = mx.y - (p.y - h.y);
    float nz = (p.z + h.z) - mn.z, pz = mx.z - (p.z - h.z);
    float dx, dy, dz;

    if (nx <= 0 || px <= 0 || ny <= 0 || py <= 0 || nz <= 0 || pz <= 0)
        return 0;

    dx = nx < px ? -nx : px;
    dy = ny < py ? -ny : py;
    dz = nz < pz ? -nz : pz;
    *out = v3(0, 0, 0);
    if (fabsf(dy) <= fabsf(dx) && fabsf(dy) <= fabsf(dz)) { out->y = dy; *axis = 1; }
    else if (fabsf(dx) <= fabsf(dz))                      { out->x = dx; *axis = 0; }
    else                                                  { out->z = dz; *axis = 2; }
    return 1;
}

static void bounce_axis(prop_t *p, int ax, float s)
{
    float v = v_get(p->vel, ax);
    if (v * s < 0.0f) {
        float sp = fabsf(v);
        if (sp > p->impact)
            p->impact = sp;
        v_set(&p->vel, ax, sp < 1.5f ? 0.0f : -v * prop_defs[p->type].bounce);
    }
    if (ax == 1 && s > 0.0f)
        p->grounded = 1;
}

static void prop_vs_box(prop_t *p, vec3 mn, vec3 mx)
{
    vec3 push;
    int ax;
    if (!push_out(p->pos, p->half, mn, mx, &push, &ax))
        return;
    p->pos = v_add(p->pos, push);
    bounce_axis(p, ax, v_get(push, ax));
}

static void prop_vs_prop(prop_t *a, prop_t *b)
{
    vec3 push;
    int ax;
    float wa, wb, s, va, vb;

    if (a->group == b->group)
        return;   /* welded together */
    if (!push_out(a->pos, a->half, v_sub(b->pos, b->half), v_add(b->pos, b->half), &push, &ax))
        return;

    /* A prop held by the physgun acts as infinitely heavy. */
    if (a->held)      { wa = 0.0f; wb = 1.0f; }
    else if (b->held) { wa = 1.0f; wb = 0.0f; }
    else              { wa = b->mass / (a->mass + b->mass); wb = 1.0f - wa; }

    a->pos = v_add(a->pos, v_scale(push, wa));
    b->pos = v_sub(b->pos, v_scale(push, wb));

    s = v_get(push, ax);
    va = v_get(a->vel, ax);
    vb = v_get(b->vel, ax);
    if ((va - vb) * s < 0.0f) {
        float v, rel = fabsf(va - vb);
        if (rel > a->impact) a->impact = rel;
        if (rel > b->impact) b->impact = rel;
        if (a->held)      v = va;
        else if (b->held) v = vb;
        else              v = (va * a->mass + vb * b->mass) / (a->mass + b->mass);
        if (!a->held) v_set(&a->vel, ax, v);
        if (!b->held) v_set(&b->vel, ax, v);
    }
    if (ax == 1) {
        if (s > 0.0f) a->grounded = 1;
        else          b->grounded = 1;
    }
}

static float inv_mass(const prop_t *p) { return (p->frozen || p->held) ? 0.0f : 1.0f / p->mass; }

static void solve_welds(void)
{
    int i;
    for (i = 0; i < MAX_WELDS; i++) {
        weld_t *w = &welds[i];
        prop_t *a, *b;
        float ia, ib, sum;
        vec3 corr, v;
        if (!w->active)
            continue;
        a = &props[w->a];
        b = &props[w->b];
        ia = inv_mass(a);
        ib = inv_mass(b);
        sum = ia + ib;
        if (sum <= 0.0f)
            continue;
        corr = v_sub(v_add(a->pos, w->off), b->pos);
        a->pos = v_sub(a->pos, v_scale(corr, ia / sum));
        b->pos = v_add(b->pos, v_scale(corr, ib / sum));
        /* Shared velocity, weighted towards the immovable side. */
        if (ia == 0.0f)      v = a->frozen ? v3(0, 0, 0) : a->vel;
        else if (ib == 0.0f) v = b->frozen ? v3(0, 0, 0) : b->vel;
        else                 v = v_scale(v_add(v_scale(a->vel, a->mass), v_scale(b->vel, b->mass)), 1.0f / (a->mass + b->mass));
        if (ia > 0.0f) a->vel = v;
        if (ib > 0.0f) b->vel = v;
    }
}

static float submerged(const prop_t *p)
{
    int i;
    float best = 0.0f;
    for (i = 0; i < num_waters; i++) {
        const water_t *w = &waters[i];
        float top, bot;
        if (p->pos.x < w->mn.x || p->pos.x > w->mx.x || p->pos.z < w->mn.z || p->pos.z > w->mx.z)
            continue;
        top = minf(w->mx.y, p->pos.y + p->half.y);
        bot = maxf(w->mn.y, p->pos.y - p->half.y);
        if (top > bot)
            best = maxf(best, (top - bot) / (2.0f * p->half.y));
    }
    return best;
}

float world_water_level(vec3 p)
{
    int i;
    for (i = 0; i < num_waters; i++) {
        const water_t *w = &waters[i];
        if (p.x >= w->mn.x && p.x <= w->mx.x && p.z >= w->mn.z && p.z <= w->mx.z &&
            p.y >= w->mn.y && p.y <= w->mx.y)
            return w->mx.y;
    }
    return NO_WATER;
}

static void update_particles(float dt)
{
    int i;
    for (i = 0; i < MAX_PARTICLES; i++) {
        particle_t *p = &parts[i];
        if (p->life <= 0.0f)
            continue;
        p->life -= dt;
        p->vel.y += p->rise * dt;
        p->vel = v_scale(p->vel, maxf(0.0f, 1.0f - 2.5f * dt));
        p->pos = v_add(p->pos, v_scale(p->vel, dt));
    }
}

void world_step(float dt)
{
    float h = dt / SUBSTEPS;
    int s, it, i, j, k;

    for (i = 0; i < MAX_PROPS; i++)
        props[i].impact = 0.0f;

    for (s = 0; s < SUBSTEPS; s++) {
        for (i = 0; i < MAX_PROPS; i++) {
            prop_t *p = &props[i];
            float f;
            if (!p->alive || p->frozen)
                continue;
            if (!p->held) {
                p->vel.y -= GRAVITY * h;
                if (p->balloons) {
                    p->vel.y += BALLOON_LIFT * p->balloons / p->mass * h;
                    p->vel = v_scale(p->vel, 1.0f - 0.8f * h);
                }
                f = submerged(p);
                if (f > 0.0f) {
                    p->vel.y += GRAVITY * f * prop_defs[p->type].buoyancy * h;
                    p->vel = v_scale(p->vel, 1.0f - 2.0f * f * h);
                }
            }
            p->vel = v_clamp_len(p->vel, MAX_SPEED);
            p->pos = v_add(p->pos, v_scale(p->vel, h));
            p->grounded = 0;
            if (p->pos.y < KILL_Y)
                p->alive = 0;
        }

        for (it = 0; it < ITERATIONS; it++) {
            for (i = 0; i < MAX_PROPS; i++) {
                prop_t *p = &props[i];
                if (!p->alive || p->frozen)
                    continue;
                for (k = 0; k < num_solids; k++)
                    prop_vs_box(p, solids[k].mn, solids[k].mx);
                for (j = 0; j < MAX_PROPS; j++) {
                    prop_t *q = &props[j];
                    if (j == i || !q->alive)
                        continue;
                    if (q->frozen) {
                        if (q->group != p->group)
                            prop_vs_box(p, v_sub(q->pos, q->half), v_add(q->pos, q->half));
                    } else if (j > i) {
                        prop_vs_prop(p, q);
                    }
                }
            }
            solve_welds();
        }

        for (i = 0; i < MAX_PROPS; i++) {
            prop_t *p = &props[i];
            float f;
            if (!p->alive || p->frozen || p->held || !p->grounded)
                continue;
            f = maxf(0.0f, 1.0f - (p->kind == KIND_BALL ? 0.5f : FRICTION) * h);
            p->vel.x *= f;
            p->vel.z *= f;
            if (p->kind != KIND_BALL && v_dot(p->vel, p->vel) < 0.01f)
                p->vel = v3(0, 0, 0);
        }
    }

    /* Explosives: hard impacts set barrels off, fuses count down. */
    for (i = 0; i < MAX_PROPS; i++) {
        prop_t *p = &props[i];
        if (!p->alive)
            continue;
        if (p->kind == KIND_BARREL && !p->armed && p->impact > BARREL_IMPACT) {
            p->armed = 1;
            p->fuse = 0.05f;
        }
        if (p->armed) {
            p->fuse -= dt;
            if (p->fuse <= 0.0f) {
                vec3 at = p->pos;
                world_remove(i, 0);
                if (p->kind == KIND_BARREL)
                    world_explode(at, 7.0f, 24.0f);
                else
                    world_explode(at, 6.0f, 20.0f);
            }
        }
    }

    update_particles(dt);
}

/* -------------------------------------------------------- player ---- */

static void player_vs_box(vec3 *pos, vec3 half, vec3 *vel, vec3 mn, vec3 mx, int was_grounded, int *grounded)
{
    vec3 push;
    int ax;
    float s;

    if (!push_out(*pos, half, mn, mx, &push, &ax))
        return;

    /* Walk up stairs and small ledges instead of stopping dead. */
    if (ax != 1 && was_grounded) {
        float rise = mx.y - (pos->y - half.y);
        if (rise > 0.0f && rise <= STEP_HEIGHT) {
            pos->y += rise + 0.001f;
            if (vel->y < 0.0f)
                vel->y = 0.0f;
            *grounded = 1;
            return;
        }
    }

    *pos = v_add(*pos, push);
    s = v_get(push, ax);
    if (v_get(*vel, ax) * s < 0.0f)
        v_set(vel, ax, 0.0f);
    if (ax == 1 && s > 0.0f)
        *grounded = 1;
}

void world_collide_player(vec3 *pos, vec3 half, vec3 *vel, int *grounded, int ignore)
{
    int was = *grounded;
    int it, i, k;

    *grounded = 0;
    for (it = 0; it < 3; it++) {
        for (k = 0; k < num_solids; k++)
            player_vs_box(pos, half, vel, solids[k].mn, solids[k].mx, was, grounded);

        for (i = 0; i < MAX_PROPS; i++) {
            prop_t *p = &props[i];
            vec3 mn, mx, push;
            int ax;

            if (!p->alive || i == ignore || p->kind == KIND_HEALTH)
                continue;
            mn = v_sub(p->pos, p->half);
            mx = v_add(p->pos, p->half);
            if (p->frozen) {
                player_vs_box(pos, half, vel, mn, mx, 0, grounded);
                continue;
            }
            if (!push_out(*pos, half, mn, mx, &push, &ax))
                continue;

            if (ax == 1) {
                if (push.y > 0.0f) {          /* standing on it */
                    pos->y += push.y;
                    if (vel->y < 0.0f)
                        vel->y = 0.0f;
                    *grounded = 1;
                } else {                      /* it's on our head: lift it */
                    p->pos.y -= push.y;
                    if (p->vel.y < vel->y)
                        p->vel.y = vel->y;
                }
            } else {                          /* shove it, heavier props shove less */
                float k2 = 3.0f / (3.0f + p->mass);
                float pv = v_get(*vel, ax);
                *pos = v_add(*pos, v_scale(push, 1.0f - k2));
                p->pos = v_sub(p->pos, v_scale(push, k2));
                if (pv * v_get(push, ax) < 0.0f)
                    v_set(&p->vel, ax, pv * k2);
            }
        }
    }
}

/* ------------------------------------------------------- queries ---- */

static int ray_box(vec3 o, vec3 d, vec3 mn, vec3 mx, float *t)
{
    float tmin = 0.0f, tmax = 1e30f;
    int a;
    for (a = 0; a < 3; a++) {
        float oo = v_get(o, a), dd = v_get(d, a), lo = v_get(mn, a), hi = v_get(mx, a);
        if (fabsf(dd) < 1e-6f) {
            if (oo < lo || oo > hi)
                return 0;
        } else {
            float inv = 1.0f / dd;
            float t1 = (lo - oo) * inv, t2 = (hi - oo) * inv;
            if (t1 > t2) { float tmp = t1; t1 = t2; t2 = tmp; }
            if (t1 > tmin) tmin = t1;
            if (t2 < tmax) tmax = t2;
            if (tmin > tmax)
                return 0;
        }
    }
    *t = tmin;
    return 1;
}

int world_raycast(vec3 o, vec3 d, float maxd, float *t_out, int *prop_out, int skip)
{
    float best = maxd, t;
    int hit = 0, i;

    *prop_out = -1;
    for (i = 0; i < num_solids; i++) {
        if (ray_box(o, d, solids[i].mn, solids[i].mx, &t) && t < best) {
            best = t;
            hit = 1;
            *prop_out = -1;
        }
    }
    for (i = 0; i < MAX_PROPS; i++) {
        prop_t *p = &props[i];
        if (!p->alive || i == skip)
            continue;
        if (ray_box(o, d, v_sub(p->pos, p->half), v_add(p->pos, p->half), &t) && t < best) {
            best = t;
            hit = 1;
            *prop_out = i;
        }
    }
    *t_out = best;
    return hit;
}

/* --------------------------------------------------------- draw ----- */

static int in_view_range(vec3 eye, vec3 mn, vec3 mx)
{
    float r = gfx_fog_end();
    float dx = eye.x - clampf(eye.x, mn.x, mx.x);
    float dy = eye.y - clampf(eye.y, mn.y, mx.y);
    float dz = eye.z - clampf(eye.z, mn.z, mx.z);
    return dx * dx + dy * dy + dz * dz < r * r;
}

static void draw_balloons(const prop_t *p)
{
    static const rgb rope = { 0.85f, 0.85f, 0.80f };
    float top = p->pos.y + p->half.y;
    float spread = minf(0.7f, 2.0f * p->half.x / p->balloons);
    int k;
    for (k = 0; k < p->balloons; k++) {
        float bx = p->pos.x + (k - (p->balloons - 1) * 0.5f) * spread;
        float by = top + 1.6f + 0.25f * k;
        rgb c = BRIGHT[(p->serial + k) % NUM_BRIGHT];
        gfx_box(v3(bx - 0.015f, top, p->pos.z - 0.015f), v3(bx + 0.015f, by - 0.38f, p->pos.z + 0.015f), rope);
        gfx_box(v3(bx - 0.3f, by - 0.38f, p->pos.z - 0.3f), v3(bx + 0.3f, by + 0.38f, p->pos.z + 0.3f), c);
    }
}

static void draw_prop(const prop_t *p, rgb c)
{
    vec3 mn = v_sub(p->pos, p->half), mx = v_add(p->pos, p->half);
    static const rgb red = { 0.85f, 0.10f, 0.10f }, yellow = { 0.95f, 0.80f, 0.15f };
    static const rgb black = { 0.05f, 0.05f, 0.05f }, white = { 1, 1, 1 };

    switch (p->kind) {
    case KIND_ERROR:
        gfx_box_checker(mn, mx, c, black, 0.25f);
        break;
    case KIND_HEALTH:
        gfx_box(mn, mx, c);
        gfx_box(v3(p->pos.x - 0.05f, mx.y - 0.01f, p->pos.z - 0.16f), v3(p->pos.x + 0.05f, mx.y + 0.012f, p->pos.z + 0.16f), red);
        gfx_box(v3(p->pos.x - 0.16f, mx.y - 0.01f, p->pos.z - 0.05f), v3(p->pos.x + 0.16f, mx.y + 0.012f, p->pos.z + 0.05f), red);
        break;
    case KIND_BARREL:
        gfx_box(mn, mx, c);
        gfx_box(v3(mn.x - 0.01f, p->pos.y + 0.12f, mn.z - 0.01f), v3(mx.x + 0.01f, p->pos.y + 0.28f, mx.z + 0.01f), yellow);
        break;
    case KIND_DYNAMITE:
        if (p->armed && ((int)(p->fuse * 20.0f) & 1))
            c = white;
        gfx_box(mn, mx, c);
        break;
    default:
        gfx_box(mn, mx, c);
        break;
    }
    if (p->balloons)
        draw_balloons(p);
}

void world_draw(vec3 eye, int highlight, int mark)
{
    static const rgb hold_tint = { 0.55f, 0.85f, 1.00f };
    static const rgb mark_tint = { 0.30f, 1.00f, 0.40f };
    int i;

    gfx_floor(-floor_ext, -floor_ext, floor_ext, floor_ext, floor_tile, floor_a, floor_b);

    for (i = 0; i < num_solids; i++) {
        solid_t *s = &solids[i];
        if (s->visible && in_view_range(eye, s->mn, s->mx))
            gfx_box(s->mn, s->mx, s->color);
    }

    for (i = 0; i < MAX_PROPS; i++) {
        prop_t *p = &props[i];
        rgb c;
        if (!p->alive || !in_view_range(eye, v_sub(p->pos, p->half), v_add(p->pos, p->half)))
            continue;
        c = p->color;
        if (p->held)
            c = mix(c, hold_tint, 0.45f);
        else if (i == mark)
            c = mix(c, mark_tint, 0.5f);
        else if (i == highlight) {
            c = shade(c, 1.3f);
            c.r += 0.08f; c.g += 0.08f; c.b += 0.08f;
        }
        draw_prop(p, c);
    }

    for (i = 0; i < MAX_PARTICLES; i++) {
        particle_t *p = &parts[i];
        float s;
        if (p->life <= 0.0f)
            continue;
        s = p->size * (0.3f + 0.7f * p->life / p->max_life);
        gfx_box(v3(p->pos.x - s, p->pos.y - s, p->pos.z - s), v3(p->pos.x + s, p->pos.y + s, p->pos.z + s), p->color);
    }
}

void world_draw_water(void)
{
    int i;
    for (i = 0; i < num_waters; i++)
        gfx_water(waters[i].mn, waters[i].mx, waters[i].color, 0x50);
}
