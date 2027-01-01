// SPDX-License-Identifier: GPL-3.0-or-later
//
// SDL for LVGL's SDL driver (LV_SDL_INCLUDE_PATH in lv_conf.h), which creates the windows
// without SDL_WINDOW_ALLOW_HIGHDPI and has no option for it: on a Retina Mac, or a Wayland
// desktop at 200 %, a window then has one pixel per point and the desktop enlarges it, soft
// text and lines (2027-01-01). With the flag it has the screen's own pixels; ui_sdl.c
// fits the display to them. X11 has no such scale: no change there
//

#pragma once

#include <SDL.h>

static inline SDL_Window *ui_sdl_create_window(const char *title, int x, int y, int w, int h, Uint32 flags)
{
	return SDL_CreateWindow(title, x, y, w, h, flags | SDL_WINDOW_ALLOW_HIGHDPI);
}

#define SDL_CreateWindow	ui_sdl_create_window
