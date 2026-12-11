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

// --trace: each window layout (window, pixels, display size) and the wheel's mapping
void ui_sdl_set_trace(bool on);
bool ui_sdl_trace(void);

// The main window (ui_sdl_set_owner), and a scope or CW decoder window kept above it
// (ui_sdl_owned; on SDL2 itself, not sdl2-compat)
void ui_sdl_set_owner(SDL_Window *main_window);
void ui_sdl_owned(SDL_Window *w);

// A display's window: resizable, wfba2's icon; w x h its design size (at least half of
// it). fit lays the window out again for a new size (its shape at the design scale;
// never smaller than w x h); user goes with it. ui_sdl_forget before the display goes
void ui_sdl_scalable(lv_display_t *disp, int32_t w, int32_t h,
		void (*fit)(lv_display_t *disp, int32_t w, int32_t h, void *user), void *user);
void ui_sdl_forget(lv_display_t *disp);

// From the SDL event filter: true for LVGL's resize (to be dropped); notes a size change
bool ui_sdl_drop_event(const SDL_Event *ev);

// From the main loop, after LVGL's timers: the size changes noted, laid out
void ui_sdl_process(void);

// The wheel's position on a window's display: the pointer's as LVGL has it, else the
// event's (window coordinates) converted
void ui_sdl_to_design(uint32_t window_id, int32_t *x, int32_t *y);

// The wheel over a widget under the pointer: a slider steps, a table scrolls; true when
// it was one
bool ui_sdl_wheel_widget(uint32_t window_id, int dy);

// A slider the wheel stepped in the last second: not set from the rig yet (its echo
// would pull it back)
bool ui_sdl_wheel_recent(const lv_obj_t *o);

// The window of a display: its size, a new size (0 x 0: the design size)
void ui_sdl_get_size(lv_display_t *disp, int *w, int *h);
void ui_sdl_set_size(lv_display_t *disp, int w, int h);
