#ifndef MAPS_H
#define MAPS_H

#include "vec.h"
#include "gfx.h"

#define NUM_MAPS      4
#define MAP_CONSTRUCT 1

/* Thumbnail shapes for the map picker, in 0..1 units measured up from the horizon. */
typedef struct { float x, y, w, h; rgb c; } thumb_rect_t;

typedef struct {
    const char *name, *desc;
    rgb zenith, fog;
    float fog_start, fog_end;
    vec3 spawn;
    float spawn_yaw;
    rgb thumb_sky, thumb_ground;
    thumb_rect_t thumb[3];
    void (*build)(void);
} map_t;

extern const map_t maps[NUM_MAPS];

void map_load(int i);

#endif
