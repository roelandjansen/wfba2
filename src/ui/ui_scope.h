// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Spectrum Scope windows, MAIN and SUB, as RS-BA1 v2: each its own SDL
// window with the spectrum, a waterfall and the scope controls of that receiver.
//

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <lvgl.h>

#include "app/link.h"
#include "app/prefs.h"

#define UI_SCOPE_W	720
#define UI_SCOPE_H	420
#define UI_SCOPE_PLOT_W	689	/* one pixel per bin of the IC-7610 / 785x / 7760 */

//
// Windows: main_sub 0 MAIN, 1 SUB
//

bool ui_scope_open(int main_sub);
void ui_scope_close(int main_sub);
bool ui_scope_is_open(int main_sub);
int ui_scope_window(uint32_t sdl_window_id);	/* MAIN / SUB of an SDL window, else -1 */

//
// Data, from the poll timer
//

void ui_scope_update(const struct link_view *v);

//
// Input: the mouse wheel at a window position; true when it tuned the receiver
//

bool ui_scope_wheel(int main_sub, int32_t x, int32_t y, int dy);

//
// Window position (screen coordinates), for the settings
//

bool ui_scope_position(int main_sub, int *x, int *y);
void ui_scope_move(int main_sub, int x, int y);
bool ui_scope_size(int main_sub, int *w, int *h);	/* the window size (it scales) */
void ui_scope_resize(int main_sub, int w, int h);	/* 0 x 0: the design size */

//
// Look (the SET dialog's settings, shared by both windows): the settings in use and
// what SET does; ui_scope_redraw after a change; the window's screen for a dialog
//

void ui_scope_settings(struct prefs_scope *s, void (*set_click)(int main_sub), void (*changed)(void));
void ui_scope_redraw(void);
lv_obj_t *ui_scope_screen(int main_sub);
lv_group_t *ui_scope_group(int main_sub);	/* its keyboard's group, for text fields */
