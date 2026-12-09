#pragma once

#define SCR_W 480
#define SCR_H 272
#define BUF_W 512

// Sets up the GE: two 16-bit (5650) colour buffers plus a 16-bit depth buffer in VRAM.
// That uses ~835KB of the 2MB of VRAM and leaves the rest for textures.
void gfx_init(void);
void gfx_shutdown(void);
// VRAM past the frame and depth buffers ([offset, 2MB) is free for textures).
unsigned int gfx_vram_free_offset(void);
#define GFX_VRAM_SIZE (2u * 1024u * 1024u)

// Opens the frame's display list and clears colour and depth.
void gfx_begin_frame(unsigned int clear_abgr);
// Closes the display list and waits for the GE to finish drawing.
void gfx_end_frame(void);
void gfx_present(int vsync);

// Flashlight: a spotlight from eye along fwd, added to depth-tested 3D geometry (ps2/gu.c).
void gu_flashlight(int on, const float eye[3], const float fwd[3]);
// The world-space bounds of the next draw (map batches): lets ps2/gu.c send it to VU1 when it
// needs no clipping. gu_vu1(0) turns the VU1 path off.
void gu_hint_bounds(const float mins[3], const float maxs[3]);
// The same in the model's own space, for lit models (props, NPCs): they go to vu1_lit.vsm.
void gu_hint_bounds_model(const float mins[3], const float maxs[3]);
void gu_vu1(int on);

// Distance fog in world units. far <= near disables it.
void gfx_set_fog(float near_dist, float far_dist, unsigned int abgr);
