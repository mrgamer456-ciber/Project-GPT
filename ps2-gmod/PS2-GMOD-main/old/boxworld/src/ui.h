#ifndef UI_H
#define UI_H

#include "input.h"

/* What the menus ask the main loop to do. */
enum { UI_NONE, UI_START_MAP, UI_RESUME, UI_CLEANUP, UI_MAIN_MENU };

void ui_open_title(void);
void ui_open_pause(void);
int  ui_active(void);
int  ui_update(const input_t *in);
int  ui_selected_map(void);
void ui_draw(void);
void ui_draw_loading(int map, float progress);

#endif
