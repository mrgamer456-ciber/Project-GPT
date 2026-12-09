#include <tamtypes.h>
#include <kernel.h>
#include <sifrpc.h>
#include <loadfile.h>
#include <iopcontrol.h>
#include <libpad.h>
#include "input.h"

#define DEADZONE 0.2f

static char pad_buf[256] __attribute__((aligned(64)));
static u16 prev_buttons;

static int pad_ready(int tries)
{
    while (tries-- > 0) {
        int s = padGetState(0, 0);
        if (s == PAD_STATE_STABLE || s == PAD_STATE_FINDCTP1)
            return 1;
        nopdelay();
    }
    return 0;
}

void input_init(void)
{
    int tries;

    /* Start from a clean IOP so the ROM pad drivers load predictably. */
    SifInitRpc(0);
    while (!SifIopReset("", 0)) {}
    while (!SifIopSync()) {}
    SifInitRpc(0);

    SifLoadModule("rom0:SIO2MAN", 0, NULL);
    SifLoadModule("rom0:PADMAN", 0, NULL);

    padInit(0);
    padPortOpen(0, 0, pad_buf);

    if (pad_ready(200000)) {
        /* Force analog (DualShock) mode so the sticks work. */
        padSetMainMode(0, 0, PAD_MMODE_DUALSHOCK, PAD_MMODE_LOCK);
        for (tries = 200000; tries > 0 && padGetReqState(0, 0) != PAD_RSTAT_COMPLETE; tries--)
            nopdelay();
        pad_ready(200000);
    }
}

static float axis(u8 raw)
{
    float v = ((int)raw - 128) / 127.0f;
    if (v > 1.0f) v = 1.0f;
    if (v < -1.0f) v = -1.0f;
    if (v > -DEADZONE && v < DEADZONE)
        return 0.0f;
    return v > 0.0f ? (v - DEADZONE) / (1.0f - DEADZONE) : (v + DEADZONE) / (1.0f - DEADZONE);
}

void input_poll(input_t *in)
{
    struct padButtonStatus b;
    u16 cur = 0;
    int s = padGetState(0, 0);

    in->lx = in->ly = in->rx = in->ry = 0.0f;

    if ((s == PAD_STATE_STABLE || s == PAD_STATE_FINDCTP1) && padRead(0, 0, &b) != 0) {
        cur = 0xffff ^ b.btns;
        if ((b.mode >> 4) == 0x07) {   /* analog mode: stick bytes are valid */
            in->lx = axis(b.ljoy_h);
            in->ly = axis(b.ljoy_v);
            in->rx = axis(b.rjoy_h);
            in->ry = axis(b.rjoy_v);
        }
    }

    in->held = cur;
    in->pressed = cur & ~prev_buttons;
    in->released = prev_buttons & ~cur;
    prev_buttons = cur;
}
