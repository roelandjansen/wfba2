// SPDX-License-Identifier: GPL-3.0-or-later
//
// Resizable windows: SDL_RenderSetLogicalSize on each display's renderer. LVGL's SDL
// driver draws its fixed-size texture with SDL_RenderCopy to the whole target, which
// the logical size scales; SDL's renderer translates mouse events to the logical
// size. LVGL answers SDL_WINDOWEVENT_RESIZED with a new display resolution (the
// layout would stay in a corner): that event is dropped, SIZE_CHANGED (which the
// renderer follows) is not.
//

#include "ui/ui_sdl.h"

#include <math.h>
#include <stdlib.h>

static SDL_Window *window_of(lv_display_t *disp)
{
	SDL_Renderer *r = disp != NULL ? lv_sdl_window_get_renderer(disp) : NULL;

	return r != NULL ? SDL_RenderGetWindow(r) : NULL;
}

//
// The window icon: 64 x 64, the toolbar's Connect tile (blue, rounded) with the power
// sign in white, drawn here so no image file is needed
//

#define C_ICON		64

static uint32_t icon_px(int x, int y)
{
	const float cx = (float)x + 0.5f - C_ICON / 2.0f;
	const float cy = (float)y + 0.5f - C_ICON / 2.0f;
	const float r = sqrtf(cx * cx + cy * cy);
	const int corner = 12;
	int dx = x < corner ? corner - x : x >= C_ICON - corner ? x - (C_ICON - corner - 1) : 0;
	int dy = y < corner ? corner - y : y >= C_ICON - corner ? y - (C_ICON - corner - 1) : 0;
	const float t = (float)y / (C_ICON - 1);
	const uint32_t top = 0x1f6fc0;
	const uint32_t bottom = 0x0c3a78;
	uint32_t rgb;

	if (dx * dx + dy * dy > corner * corner)
		return 0;	/* transparent corner */

	// The power sign: a ring open at the top, a bar through the gap
	if ((r > 15.0f && r < 21.0f && !(cy < 0.0f && fabsf(cx) < 9.0f)) ||
			(fabsf(cx) < 3.0f && cy > -24.0f && cy < -2.0f))
		return 0xffffffffu;

	rgb = ((uint32_t)((float)((top >> 16) & 0xff) * (1.0f - t) + (float)((bottom >> 16) & 0xff) * t) << 16) |
		((uint32_t)((float)((top >> 8) & 0xff) * (1.0f - t) + (float)((bottom >> 8) & 0xff) * t) << 8) |
		(uint32_t)((float)(top & 0xff) * (1.0f - t) + (float)(bottom & 0xff) * t);
	return 0xff000000u | rgb;
}

static void set_icon(SDL_Window *win)
{
	static uint32_t px[C_ICON * C_ICON];
	static bool drawn;
	SDL_Surface *s;

	if (!drawn) {
		for (int y = 0; y < C_ICON; y++) {
			for (int x = 0; x < C_ICON; x++)
				px[y * C_ICON + x] = icon_px(x, y);
		}
		drawn = true;
	}
	s = SDL_CreateRGBSurfaceWithFormatFrom(px, C_ICON, C_ICON, 32, C_ICON * 4, SDL_PIXELFORMAT_ARGB8888);
	if (s == NULL)
		return;
	SDL_SetWindowIcon(win, s);
	SDL_FreeSurface(s);
}

void ui_sdl_init(void)
{
	// The program's own name for the desktop (X11 WM_CLASS, Wayland app id, the sound
	// server): without it the windows showed up as the terminal they were started from.
	// Set before SDL starts; an environment value already set wins
	setenv("SDL_VIDEO_X11_WMCLASS", "wfba2", 0);
	setenv("SDL_VIDEO_WAYLAND_WMCLASS", "wfba2", 0);
	SDL_SetHint(SDL_HINT_APP_NAME, "wfba2");
	SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "linear");
}

void ui_sdl_scalable(lv_display_t *disp, int32_t w, int32_t h)
{
	SDL_Renderer *r = disp != NULL ? lv_sdl_window_get_renderer(disp) : NULL;
	SDL_Window *win = window_of(disp);

	if (r == NULL || win == NULL)
		return;
	SDL_RenderSetLogicalSize(r, (int)w, (int)h);
	SDL_SetWindowResizable(win, SDL_TRUE);
	SDL_SetWindowMinimumSize(win, (int)w / 2, (int)h / 2);
	set_icon(win);
}

bool ui_sdl_drop_event(const SDL_Event *ev)
{
	return ev->type == SDL_WINDOWEVENT && ev->window.event == SDL_WINDOWEVENT_RESIZED;
}

void ui_sdl_to_design(uint32_t window_id, int32_t *x, int32_t *y)
{
	SDL_Window *win = SDL_GetWindowFromID(window_id);
	SDL_Renderer *r = win != NULL ? SDL_GetRenderer(win) : NULL;
	float lx;
	float ly;

	if (r == NULL)
		return;
	SDL_RenderWindowToLogical(r, (int)*x, (int)*y, &lx, &ly);
	*x = (int32_t)lx;
	*y = (int32_t)ly;
}

void ui_sdl_get_size(lv_display_t *disp, int *w, int *h)
{
	SDL_Window *win = window_of(disp);

	*w = 0;
	*h = 0;
	if (win != NULL)
		SDL_GetWindowSize(win, w, h);
}

void ui_sdl_set_size(lv_display_t *disp, int w, int h)
{
	SDL_Window *win = window_of(disp);

	if (win == NULL)
		return;
	if (w <= 0 || h <= 0) {
		w = (int)lv_display_get_horizontal_resolution(disp);
		h = (int)lv_display_get_vertical_resolution(disp);
	}
	SDL_SetWindowSize(win, w, h);
}
