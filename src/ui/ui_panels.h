// SPDX-License-Identifier: GPL-3.0-or-later
//
// The toolbar's CW Keyer, Voice, Set Mode and Memory panels, over the main window's
// display:
// CW Keyer has the memories M1-M8 (edited in place, kept in the settings file),
// SEND for each, STOP and the key speed; Voice plays T1-T8 or stops; Set Mode has the
// rig's level settings (the selected receiver's, and the rig's); Memory lists the
// memory channels and recalls, writes or clears one.
//

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <lvgl.h>

#include "app/link.h"
#include "app/prefs.h"

//
// Panels: changed is called when a keyer memory was edited (to save the settings)
//

void ui_panels_create(lv_obj_t *screen, struct prefs *prefs, void (*changed)(void));
void ui_panels_keyer_toggle(void);
void ui_panels_voice_toggle(void);
void ui_panels_setmode_toggle(void);
void ui_panels_memory_toggle(void);
bool ui_panels_keyer_open(void);
bool ui_panels_voice_open(void);
bool ui_panels_setmode_open(void);
bool ui_panels_memory_open(void);

// The Memory window (2026-12-22, a window of its own; toggle from the main loop): close it,
// CLOSE pressed (taken once), an SDL event's window is it, its place and size, put it at a
// place (w, h 0: the design size)
void ui_panels_memory_close(void);
bool ui_panels_memory_take_close(void);
bool ui_panels_memory_window(uint32_t sdl_window_id);
bool ui_panels_memory_position(int *x, int *y);
bool ui_panels_memory_size(int *w, int *h);
void ui_panels_memory_place(int x, int y, int w, int h);
void ui_panels_update(const struct link_view *v);
