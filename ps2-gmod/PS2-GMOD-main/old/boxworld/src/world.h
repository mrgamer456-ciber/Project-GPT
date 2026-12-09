#ifndef WORLD_H
#define WORLD_H

#include "vec.h"
#include "gfx.h"

#define MAX_PROPS     64
#define MAX_SOLIDS    128
#define MAX_WATER     4
#define MAX_WELDS     64
#define MAX_BALLOONS  4
#define NO_WATER      -1e9f

/* prop_defs layout: spawn-menu props, then entities, then tool-only things. */
#define NUM_SPAWN_PROPS 12
#define FIRST_ENTITY    12
#define NUM_ENTITIES    4
#define DEF_DYNAMITE    16
#define NUM_PROP_DEFS   17

enum { KIND_PROP, KIND_BALL, KIND_HEALTH, KIND_BARREL, KIND_ERROR, KIND_DYNAMITE };

/* Props are axis-aligned boxes: no rotation, but they stack, slide, float and get thrown. */
typedef struct {
    vec3 pos, half, vel;
    rgb color;
    float mass, impact, fuse;
    int type, kind, serial, group, balloons;
    int alive, frozen, held, grounded, armed;
} prop_t;

typedef struct {
    vec3 mn, mx;
    rgb color;
    int visible;
} solid_t;

typedef struct {
    vec3 mn, mx;
    rgb color;
} water_t;

typedef struct {
    const char *name;
    vec3 half;
    rgb color;
    float density, buoyancy, bounce;
    int kind;
} prop_def_t;

typedef struct { vec3 pos; float radius; } boom_t;

extern prop_t props[MAX_PROPS];
extern const prop_def_t prop_defs[NUM_PROP_DEFS];

/* Map building */
void world_reset(void);
void world_set_floor(float extent, float tile, rgb a, rgb b);
void world_add_solid(float x0, float y0, float z0, float x1, float y1, float z1, rgb c, int visible);
void world_add_water(float x0, float y0, float z0, float x1, float y1, float z1, rgb c);

/* Props */
int  world_spawn(int type, vec3 pos);   /* returns index or -1 at the prop limit */
void world_remove(int i, int effect);
void world_clear(void);
int  world_count(void);
int  world_weld(int a, int b);
int  world_unweld(int a);
void world_explode(vec3 pos, float radius, float power);
int  world_pop_boom(boom_t *out);
void world_burst(vec3 pos, rgb c, int n, float speed, float life, float size);
float world_rand(void);

/* Simulation and queries */
void  world_step(float dt);
void  world_collide_player(vec3 *pos, vec3 half, vec3 *vel, int *grounded, int ignore);
int   world_raycast(vec3 o, vec3 d, float maxd, float *t, int *prop, int skip);
float world_water_level(vec3 p);   /* surface height if p is in water, else NO_WATER */

void world_draw(vec3 eye, int highlight, int mark);
void world_draw_water(void);

#endif
