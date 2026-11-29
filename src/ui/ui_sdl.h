// SPDX-License-Identifier: GPL-3.0-or-later
//
// Resizable windows: every LVGL display keeps its design size (the absolute layout of
// RS-BA1); SDL scales the picture to the window, keeping the aspect (black bars where
// the window is wider or taller) and maps the pointer back. LVGL's own resize handling
// (a new resolution) is kept out by ui_sdl_event_filter.
//

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <SDL.h>
#include <lvgl.h>

// Before the first window (before SDL starts): the program's name for the desktop,
// smooth scaling
void ui_sdl_init(void);

// A display's window scales its design size w x h, at least half of it; wfba2's icon
void ui_sdl_scalable(lv_display_t *disp, int32_t w, int32_t h);

// From an SDL event filter: true when the event is LVGL's resize (to be dropped)
bool ui_sdl_drop_event(const SDL_Event *ev);

// A window position (as SDL events give it) to the design coordinates of its display
void ui_sdl_to_design(uint32_t window_id, int32_t *x, int32_t *y);

// The window of a display: its size, a new size (0 x 0: the design size)
void ui_sdl_get_size(lv_display_t *disp, int *w, int *h);
void ui_sdl_set_size(lv_display_t *disp, int w, int h);
