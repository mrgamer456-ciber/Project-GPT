#ifndef VEC_H
#define VEC_H

#include <math.h>

typedef struct { float x, y, z; } vec3;

static inline vec3 v3(float x, float y, float z) { vec3 r = { x, y, z }; return r; }
static inline vec3 v_add(vec3 a, vec3 b) { return v3(a.x + b.x, a.y + b.y, a.z + b.z); }
static inline vec3 v_sub(vec3 a, vec3 b) { return v3(a.x - b.x, a.y - b.y, a.z - b.z); }
static inline vec3 v_scale(vec3 a, float s) { return v3(a.x * s, a.y * s, a.z * s); }
static inline float v_dot(vec3 a, vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static inline float v_len(vec3 a) { return sqrtf(v_dot(a, a)); }

static inline vec3 v_norm(vec3 a)
{
    float l = v_len(a);
    return l > 1e-6f ? v_scale(a, 1.0f / l) : v3(0.0f, 0.0f, 0.0f);
}

static inline vec3 v_clamp_len(vec3 a, float max)
{
    float l = v_len(a);
    return l > max ? v_scale(a, max / l) : a;
}

static inline float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
static inline float maxf(float a, float b) { return a > b ? a : b; }
static inline float minf(float a, float b) { return a < b ? a : b; }

/* Component access by axis index (0 = x, 1 = y, 2 = z). */
static inline float v_get(vec3 v, int a) { return a == 0 ? v.x : (a == 1 ? v.y : v.z); }
static inline void v_set(vec3 *v, int a, float f)
{
    if (a == 0) v->x = f;
    else if (a == 1) v->y = f;
    else v->z = f;
}

#endif
