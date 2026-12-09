#ifndef INPUT_H
#define INPUT_H

#include <tamtypes.h>
#include <libpad.h>   /* PAD_CROSS, PAD_R1, ... */

typedef struct {
    u16 held, pressed, released;
    float lx, ly, rx, ry;   /* -1..1, deadzoned; up/left is negative */
} input_t;

void input_init(void);
void input_poll(input_t *in);

#endif
