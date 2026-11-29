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

static SDL_Window *window_of(lv_display_t *disp)
{
	SDL_Renderer *r = disp != NULL ? lv_sdl_window_get_renderer(disp) : NULL;

	return r != NULL ? SDL_RenderGetWindow(r) : NULL;
}

void ui_sdl_init(void)
{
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
