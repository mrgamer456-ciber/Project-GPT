/*
 * Map layouts. Everything is built from axis-aligned boxes and water volumes.
 */
#include "maps.h"
#include "world.h"

#define S world_add_solid

static rgb C(float r, float g, float b) { rgb c = { r, g, b }; return c; }
static rgb shade(rgb c, float k) { return C(c.r * k, c.g * k, c.b * k); }

static void perimeter(float e, float h, rgb c, int visible)
{
    S(-e - 1, 0, -e - 1, e + 1, h, -e, c, visible);
    S(-e - 1, 0, e, e + 1, h, e + 1, c, visible);
    S(-e - 1, 0, -e, -e, h, e, c, visible);
    S(e, 0, -e, e + 1, h, e, c, visible);
}

/* n steps along x from x0 in direction dir, step i is dh*(i+1) tall. */
static void stairs_x(float x0, float dir, float z0, float z1, int n, float dh, float depth, rgb c)
{
    int i;
    for (i = 0; i < n; i++) {
        float xa = x0 + dir * depth * i, xb = xa + dir * depth;
        S(xa < xb ? xa : xb, 0, z0, xa < xb ? xb : xa, dh * (i + 1), z1, shade(c, (i & 1) ? 0.9f : 1.0f), 1);
    }
}

/* ------------------------------------------------------ gm_flatgrass -- */

static void build_flatgrass(void)
{
    world_set_floor(100, 8, C(0.36f, 0.58f, 0.24f), C(0.33f, 0.55f, 0.22f));
    perimeter(64, 40, C(0, 0, 0), 0);
    S(-10, 0, 30, 10, 12, 50, C(0.58f, 0.58f, 0.58f), 1);
    world_spawn(0, v3(3, 0.5f, 6));
    world_spawn(0, v3(4.2f, 0.5f, 6));
    world_spawn(12, v3(-3, 0.2f, 5));
}

/* ------------------------------------------------------ gm_construct -- */

static void build_construct(void)
{
    rgb orange = C(0.86f, 0.50f, 0.20f), gray = C(0.52f, 0.53f, 0.56f);
    rgb conc = C(0.70f, 0.69f, 0.66f), wall = C(0.42f, 0.45f, 0.50f);
    rgb tower = C(0.30f, 0.32f, 0.36f), roof = C(0.45f, 0.45f, 0.47f);
    rgb pool = C(0.85f, 0.85f, 0.88f);

    world_set_floor(48, 4, C(0.56f, 0.56f, 0.58f), C(0.47f, 0.47f, 0.50f));
    perimeter(48, 6, wall, 1);

    /* The white building: a hollow room with a doorway and a roof you can climb onto. */
    S(10, 0, 8, 10.5f, 4, 13, conc, 1);
    S(10, 0, 15, 10.5f, 4, 20, conc, 1);
    S(10, 2.6f, 13, 10.5f, 4, 15, conc, 1);
    S(21.5f, 0, 8, 22, 4, 20, conc, 1);
    S(10.5f, 0, 19.5f, 21.5f, 4, 20, conc, 1);
    S(10.5f, 0, 8, 21.5f, 4, 8.5f, conc, 1);
    S(10, 4, 8, 22, 4.4f, 20, roof, 1);
    S(14, 0, 13, 17, 0.9f, 15.5f, C(0.45f, 0.30f, 0.18f), 1);   /* table */
    {
        int i;
        for (i = 0; i < 15; i++)
            S(10 + 0.8f * i, 0, 5, 10 + 0.8f * (i + 1), (4.4f / 15) * (i + 1), 8,
              shade(orange, (i & 1) ? 0.9f : 1.0f), 1);
    }

    /* Raised platform with steps down to the east. */
    S(-22, 0, 10, -12, 1.5f, 18, gray, 1);
    stairs_x(-9.6f, -1, 12, 16, 4, 0.3f, 0.6f, gray);

    /* The pool, with steps up the outside and down the inside. */
    S(-26, 0, -32, -10, 1.7f, -31.5f, pool, 1);
    S(-26, 0, -20.5f, -10, 1.7f, -20, pool, 1);
    S(-26, 0, -31.5f, -25.5f, 1.7f, -20.5f, pool, 1);
    S(-10.5f, 0, -31.5f, -10, 1.7f, -20.5f, pool, 1);
    stairs_x(-7, -1, -28, -24, 5, 0.3f, 0.6f, gray);
    stairs_x(-13.5f, 1, -28, -24, 5, 0.3f, 0.6f, pool);
    world_add_water(-25.5f, 0, -31.5f, -10.5f, 1.6f, -20.5f, C(0.20f, 0.48f, 0.78f));

    /* Dev pillars, the tower and a low wall to stack things against. */
    S(-16, 0, -16, -15, 4, -15, orange, 1);
    S(-10, 0, -16, -9, 4, -15, orange, 1);
    S(-4, 0, -16, -3, 4, -15, orange, 1);
    S(24, 0, -24, 30, 10, -18, tower, 1);
    S(-6, 0, 22, 6, 1, 22.6f, conc, 1);

    world_spawn(0, v3(3, 0.5f, -4));
    world_spawn(0, v3(3, 1.5f, -4));
    world_spawn(1, v3(-3, 1.0f, 0));
    world_spawn(3, v3(5, 0.55f, -1));
    world_spawn(5, v3(3, 2.3f, -4));
    world_spawn(14, v3(22, 0.56f, -16));
    world_spawn(14, v3(23, 0.56f, -14.5f));
    world_spawn(13, v3(-2, 0.12f, -8));
    world_spawn(0, v3(-18, 1.2f, -26));
}

/* ------------------------------------------------------- gm_bigcity -- */

static void build_bigcity(void)
{
    static const rgb tones[] = {
        { 0.55f, 0.55f, 0.58f }, { 0.62f, 0.52f, 0.42f }, { 0.40f, 0.44f, 0.52f },
        { 0.70f, 0.68f, 0.62f }, { 0.48f, 0.36f, 0.30f },
    };
    rgb walk = C(0.60f, 0.60f, 0.62f), conc = C(0.72f, 0.72f, 0.70f);
    u32 r = 7;
    int bx, bz;

    world_set_floor(84, 8, C(0.20f, 0.20f, 0.22f), C(0.23f, 0.23f, 0.25f));
    perimeter(80, 24, C(0.35f, 0.36f, 0.40f), 1);

    for (bz = 0; bz < 5; bz++) {
        for (bx = 0; bx < 5; bx++) {
            float ox = -75.0f + 32.0f * bx, oz = -75.0f + 32.0f * bz;
            float h1, h2;
            rgb c1, c2;

            S(ox, 0, oz, ox + 22, 0.2f, oz + 22, walk, 1);

            if (bx == 2 && bz == 2) {   /* central plaza with a fountain */
                S(-4, 0.2f, -4, 4, 1.0f, -3.6f, conc, 1);
                S(-4, 0.2f, 3.6f, 4, 1.0f, 4, conc, 1);
                S(-4, 0.2f, -3.6f, -3.6f, 1.0f, 3.6f, conc, 1);
                S(3.6f, 0.2f, -3.6f, 4, 1.0f, 3.6f, conc, 1);
                S(-0.4f, 0.2f, -0.4f, 0.4f, 2.4f, 0.4f, conc, 1);
                world_add_water(-3.6f, 0.2f, -3.6f, 3.6f, 0.85f, 3.6f, C(0.25f, 0.50f, 0.75f));
                continue;
            }

            r = r * 1103515245u + 12345u; h1 = 6.0f + (r >> 16) % 23; c1 = tones[(r >> 8) % 5];
            r = r * 1103515245u + 12345u; h2 = 6.0f + (r >> 16) % 23; c2 = tones[(r >> 8) % 5];
            if ((r >> 4) & 1) {
                S(ox + 2, 0.2f, oz + 2, ox + 20, h1, oz + 20, c1, 1);
            } else {
                S(ox + 2, 0.2f, oz + 2, ox + 10, h1, oz + 20, c1, 1);
                S(ox + 12, 0.2f, oz + 2, ox + 20, h2, oz + 20, c2, 1);
            }
        }
    }

    world_spawn(14, v3(-14, 0.56f, -40));
    world_spawn(14, v3(-18, 0.56f, -38));
    world_spawn(8, v3(-14, 1.31f, -20));
    world_spawn(3, v3(-19, 0.56f, -48));
    world_spawn(1, v3(-12, 1.0f, -50));
}

/* ------------------------------------------------------- gm_islands -- */

static void island(float cx, float cz, float r)
{
    static const float heights[4] = { 2.4f, 2.8f, 3.2f, 3.6f };
    rgb sand = C(0.86f, 0.78f, 0.52f);
    int k;
    /* Terraces climb out of the sea so you can walk up from the water. */
    for (k = 0; k < 4; k++) {
        float rr = r + (3 - k);
        S(cx - rr, 0, cz - rr, cx + rr, heights[k], cz + rr, shade(sand, 0.85f + 0.05f * k), 1);
    }
    S(cx - r * 0.7f, 0, cz - r * 0.7f, cx + r * 0.7f, 4.0f, cz + r * 0.7f, C(0.35f, 0.62f, 0.25f), 1);
}

static void palm(float x, float z)
{
    S(x - 0.2f, 4.0f, z - 0.2f, x + 0.2f, 9.0f, z + 0.2f, C(0.45f, 0.32f, 0.18f), 1);
    S(x - 2.0f, 9.0f, z - 0.6f, x + 2.0f, 9.3f, z + 0.6f, C(0.20f, 0.55f, 0.18f), 1);
    S(x - 0.6f, 9.0f, z - 2.0f, x + 0.6f, 9.3f, z + 2.0f, C(0.18f, 0.50f, 0.16f), 1);
}

static void build_islands(void)
{
    rgb wood = C(0.55f, 0.40f, 0.24f);

    world_set_floor(90, 8, C(0.72f, 0.66f, 0.46f), C(0.68f, 0.62f, 0.43f));
    perimeter(80, 20, C(0, 0, 0), 0);
    world_add_water(-80, 0, -80, 80, 3.0f, 80, C(0.12f, 0.45f, 0.65f));

    island(0, 0, 8);
    island(32, 22, 5);
    island(-30, 26, 6);
    island(26, -32, 4);
    island(-36, -24, 5);
    palm(-2, 2);
    palm(3, -3);
    palm(-30, 26);
    palm(32, 22);

    /* Dock off the main island. */
    S(10, 3.3f, -1, 24, 3.5f, 1, wood, 1);
    S(23.6f, 0, -1, 24, 3.3f, -0.6f, wood, 1);
    S(23.6f, 0, 0.6f, 24, 3.3f, 1, wood, 1);

    world_spawn(0, v3(-3, 4.5f, -4));
    world_spawn(2, v3(2, 4.1f, 4));
    world_spawn(0, v3(16, 3.0f, 6));
    world_spawn(0, v3(18, 3.0f, -6));
    world_spawn(12, v3(0, 4.3f, 5));
}

/* ------------------------------------------------------------ table -- */

const map_t maps[NUM_MAPS] = {
    { "GM_FLATGRASS", "A HUGE OPEN FIELD OF GRASS.\nPLENTY OF ROOM TO BUILD.",
      { 0.22f, 0.45f, 0.85f }, { 0.75f, 0.84f, 0.95f }, 30.0f, 75.0f,
      { 0.0f, 0.9f, 0.0f }, 0.0f,
      { 0.55f, 0.72f, 0.95f }, { 0.36f, 0.58f, 0.24f },
      { { 0.55f, 0, 0.20f, 0.30f, { 0.58f, 0.58f, 0.58f } } },
      build_flatgrass },
    { "GM_CONSTRUCT", "THE CLASSIC. A BUILDING,\nA POOL, A TOWER AND STAIRS.",
      { 0.26f, 0.46f, 0.80f }, { 0.72f, 0.81f, 0.92f }, 22.0f, 58.0f,
      { 0.0f, 0.9f, -12.0f }, 0.0f,
      { 0.55f, 0.70f, 0.90f }, { 0.52f, 0.52f, 0.55f },
      { { 0.50f, 0, 0.32f, 0.25f, { 0.70f, 0.69f, 0.66f } },
        { 0.12f, 0, 0.08f, 0.50f, { 0.30f, 0.32f, 0.36f } },
        { 0.33f, 0, 0.04f, 0.20f, { 0.86f, 0.50f, 0.20f } } },
      build_construct },
    { "GM_BIGCITY", "CITY BLOCKS, LONG ROADS\nAND A FOUNTAIN PLAZA.",
      { 0.35f, 0.42f, 0.55f }, { 0.62f, 0.66f, 0.72f }, 20.0f, 60.0f,
      { -16.0f, 0.9f, -60.0f }, 0.0f,
      { 0.55f, 0.60f, 0.68f }, { 0.22f, 0.22f, 0.24f },
      { { 0.05f, 0, 0.20f, 0.65f, { 0.55f, 0.55f, 0.58f } },
        { 0.32f, 0, 0.16f, 0.40f, { 0.62f, 0.52f, 0.42f } },
        { 0.60f, 0, 0.28f, 0.80f, { 0.40f, 0.44f, 0.52f } } },
      build_bigcity },
    { "GM_ISLANDS", "SANDY ISLANDS IN OPEN SEA.\nPROPS FLOAT. SO DO YOU.",
      { 0.20f, 0.50f, 0.90f }, { 0.70f, 0.85f, 0.95f }, 28.0f, 70.0f,
      { 0.0f, 4.9f, 0.0f }, 1.5708f,
      { 0.55f, 0.78f, 0.98f }, { 0.12f, 0.45f, 0.65f },
      { { 0.25f, 0, 0.45f, 0.10f, { 0.86f, 0.78f, 0.52f } },
        { 0.46f, 0.10f, 0.03f, 0.35f, { 0.45f, 0.32f, 0.18f } },
        { 0.38f, 0.45f, 0.19f, 0.05f, { 0.20f, 0.55f, 0.18f } } },
      build_islands },
};

void map_load(int i)
{
    const map_t *m = &maps[i];
    world_reset();
    gfx_set_atmosphere(m->zenith, m->fog, m->fog_start, m->fog_end);
    m->build();
}
