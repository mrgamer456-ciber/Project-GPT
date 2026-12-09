// DualShock 2 -> the engine's PSP-style InputState.
//
//   Left stick   move              Right stick  look (InputState.rx/ry)
//   X            jump / select     O            back
//   R1 or R2     fire (PSP R)      L1 or L2     PSP L (jump, freeze held prop)
//   D-pad, Start, Select, Square, Triangle: same as the PSP

#include <kernel.h>
#include <libpad.h>
#include <math.h>
#include <string.h>

#include "input.h"

#define DEADZONE 0.2f

static char g_pad_buf[256] __attribute__((aligned(64)));
static unsigned int g_prev;
static int g_mode_set;

static int pad_ready(void) {
    int s = padGetState(0, 0);
    return s == PAD_STATE_STABLE || s == PAD_STATE_FINDCTP1;
}

void input_init(void) {
    padInit(0);
    padPortOpen(0, 0, g_pad_buf);
    g_prev = 0;
    g_mode_set = 0;
}

static float axis(unsigned char raw) {
    float v = ((float)raw - 128.0f) / 127.0f;
    float a = fabsf(v);
    if (a < DEADZONE) return 0.0f;
    float s = (a - DEADZONE) / (1.0f - DEADZONE);
    if (s > 1.0f) s = 1.0f;
    return v < 0.0f ? -s : s;
}

void input_update(InputState *in) {
    memset(in, 0, sizeof(*in));
    unsigned int psp = 0;
    if (pad_ready()) {
        if (!g_mode_set) {
            // Analog (DualShock) mode, locked so the Analog button can't turn the sticks off
            padSetMainMode(0, 0, PAD_MMODE_DUALSHOCK, PAD_MMODE_LOCK);
            g_mode_set = 1;
        }
        struct padButtonStatus b;
        if (padRead(0, 0, &b) != 0) {
            unsigned int d = 0xFFFF ^ b.btns;
            if (d & PAD_SELECT) psp |= PSP_CTRL_SELECT;
            if (d & PAD_START) psp |= PSP_CTRL_START;
            if (d & PAD_UP) psp |= PSP_CTRL_UP;
            if (d & PAD_RIGHT) psp |= PSP_CTRL_RIGHT;
            if (d & PAD_DOWN) psp |= PSP_CTRL_DOWN;
            if (d & PAD_LEFT) psp |= PSP_CTRL_LEFT;
            if (d & (PAD_L1 | PAD_L2)) psp |= PSP_CTRL_LTRIGGER;
            if (d & (PAD_R1 | PAD_R2)) psp |= PSP_CTRL_RTRIGGER;
            if (d & PAD_TRIANGLE) psp |= PSP_CTRL_TRIANGLE;
            if (d & PAD_CIRCLE) psp |= PSP_CTRL_CIRCLE;
            if (d & PAD_CROSS) psp |= PSP_CTRL_CROSS;
            if (d & PAD_SQUARE) psp |= PSP_CTRL_SQUARE;
            if ((b.mode >> 4) == 0x07) { // analog: the stick bytes are valid
                in->ax = axis(b.ljoy_h);
                in->ay = axis(b.ljoy_v);
                in->rx = axis(b.rjoy_h);
                in->ry = axis(b.rjoy_v);
            }
        }
    } else {
        g_mode_set = 0; // re-send the mode after a reconnect
    }
    in->held = psp;
    in->pressed = psp & ~g_prev;
    in->released = ~psp & g_prev;
    g_prev = psp;
}
