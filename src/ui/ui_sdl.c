// SPDX-License-Identifier: GPL-3.0-or-later
//
// Resizable windows. Each display has a design size (the RS-BA1 layout). A window of
// another shape gets a display of its own shape at the scale the design size allows
// (the design size fills it one way, the other way grows), SDL scales that to the
// window (SDL_RenderSetLogicalSize, the pointer mapped back) and the window lays itself
// out again for the new size: the panels fill the window, no black bars.
//
// LVGL's SDL driver answers its own SDL_WINDOWEVENT_RESIZED with the window's pixel size
// as the resolution (the layout would sit in a corner, unscaled): that event is dropped;
// SIZE_CHANGED (which SDL's renderer follows) is kept and handled here, in the main loop.
// A resolution set from outside makes the driver size the window to it in pixels; its
// flag against that (ignore_size_chg) is private to lv_sdl_window.c, so the driver's
// structure of LVGL 9.2.2 is mirrored below and checked against the display before use.
//

#include "ui/ui_sdl.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static SDL_Window *window_of(lv_display_t *disp)
{
	SDL_Renderer *r = disp != NULL ? lv_sdl_window_get_renderer(disp) : NULL;

	return r != NULL ? SDL_RenderGetWindow(r) : NULL;
}


//
// LVGL 9.2.2 lv_sdl_window.c: its lv_sdl_window_t (LV_USE_DRAW_SDL 0), for the one flag
// that keeps it from sizing the window to a resolution set here. Used only when its
// window and renderer match the display's (a changed LVGL: the old scaling, with bars)
//

struct lv_sdl_window_mirror {
	SDL_Window *window;
	SDL_Renderer *renderer;
	SDL_Texture *texture;
	uint8_t *fb1;
	uint8_t *fb2;
	uint8_t *fb_act;
	uint8_t *buf1;
	uint8_t *buf2;
	uint8_t *rotated_buf;
	size_t rotated_buf_size;
	uint8_t zoom;
	uint8_t ignore_size_chg;
};

static struct lv_sdl_window_mirror *mirror_of(lv_display_t *disp)
{
	struct lv_sdl_window_mirror *m = lv_display_get_driver_data(disp);

	if (m == NULL || m->renderer != lv_sdl_window_get_renderer(disp) || m->window != window_of(disp))
		return NULL;
	return m;
}

//
// The windows: design size, the layout callback, a size change waiting
//

#define C_WINDOWS	4
#define C_GROW_MAX	3	/* a display grows to 3x its design size at most, either way */

static struct {
	lv_display_t *disp;
	uint32_t id;
	int32_t w;
	int32_t h;
	void (*fit)(lv_display_t *disp, int32_t w, int32_t h, void *user);
	void *user;
	bool pending;
	int fit_ww;		/* the window (points) and its pixels when last fitted */
	int fit_wh;
	int fit_pw;
	int fit_ph;
} G_WIN[C_WINDOWS];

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

void ui_sdl_scalable(lv_display_t *disp, int32_t w, int32_t h,
		void (*fit)(lv_display_t *disp, int32_t w, int32_t h, void *user), void *user)
{
	SDL_Renderer *r = disp != NULL ? lv_sdl_window_get_renderer(disp) : NULL;
	SDL_Window *win = window_of(disp);

	if (r == NULL || win == NULL)
		return;
	SDL_RenderSetLogicalSize(r, (int)w, (int)h);
	SDL_SetWindowResizable(win, SDL_TRUE);
	SDL_SetWindowMinimumSize(win, (int)w / 2, (int)h / 2);
	set_icon(win);
	for (int i = 0; i < C_WINDOWS; i++) {
		if (G_WIN[i].disp == NULL || G_WIN[i].disp == disp) {
			G_WIN[i].disp = disp;
			G_WIN[i].id = SDL_GetWindowID(win);
			G_WIN[i].w = w;
			G_WIN[i].h = h;
			G_WIN[i].fit = fit;
			G_WIN[i].user = user;
			G_WIN[i].pending = false;
			return;
		}
	}
}

void ui_sdl_forget(lv_display_t *disp)
{
	for (int i = 0; i < C_WINDOWS; i++) {
		if (G_WIN[i].disp == disp)
			memset(&G_WIN[i], 0, sizeof(G_WIN[i]));
	}
}

bool ui_sdl_drop_event(const SDL_Event *ev)
{
	if (ev->type != SDL_WINDOWEVENT)
		return false;
	if (ev->window.event == SDL_WINDOWEVENT_SIZE_CHANGED) {
		for (int i = 0; i < C_WINDOWS; i++) {
			if (G_WIN[i].disp != NULL && G_WIN[i].id == ev->window.windowID)
				G_WIN[i].pending = true;
		}
		return false;
	}
	return ev->window.event == SDL_WINDOWEVENT_RESIZED;
}

// The display of a window of ww x wh: its own shape at the scale of the design size
static void fit_window(int i)
{
	lv_display_t *disp = G_WIN[i].disp;
	struct lv_sdl_window_mirror *m = mirror_of(disp);
	SDL_Window *win = window_of(disp);
	int ww;
	int wh;
	double k;
	int32_t lw;
	int32_t lh;

	if (m == NULL || win == NULL)
		return;
	SDL_GetWindowSize(win, &ww, &wh);
	G_WIN[i].fit_ww = ww;
	G_WIN[i].fit_wh = wh;
	if (SDL_GetRendererOutputSize(m->renderer, &G_WIN[i].fit_pw, &G_WIN[i].fit_ph) != 0) {
		G_WIN[i].fit_pw = 0;
		G_WIN[i].fit_ph = 0;
	}
	if (ww <= 0 || wh <= 0)
		return;
	k = (double)ww / G_WIN[i].w < (double)wh / G_WIN[i].h ? (double)ww / G_WIN[i].w : (double)wh / G_WIN[i].h;
	lw = (int32_t)lround(ww / k);
	lh = (int32_t)lround(wh / k);
	if (lw < G_WIN[i].w)
		lw = G_WIN[i].w;
	if (lh < G_WIN[i].h)
		lh = G_WIN[i].h;
	// Not past 3x the design size either way, nor the renderer's largest texture: a
	// window far narrower or wider than its shape made the display (and its texture)
	// so tall or wide that the GPU could not hold it (a crash on a narrow scope window,
	// 2026-11-29). Beyond that the window gets bars at the sides or top again
	{
		SDL_RendererInfo info;
		int32_t max_w = G_WIN[i].w * C_GROW_MAX;
		int32_t max_h = G_WIN[i].h * C_GROW_MAX;

		if (SDL_GetRendererInfo(m->renderer, &info) == 0) {
			if (info.max_texture_width > 0 && max_w > info.max_texture_width)
				max_w = info.max_texture_width;
			if (info.max_texture_height > 0 && max_h > info.max_texture_height)
				max_h = info.max_texture_height;
		}
		if (lw > max_w)
			lw = max_w;
		if (lh > max_h)
			lh = max_h;
	}
	if (lw != lv_display_get_horizontal_resolution(disp) || lh != lv_display_get_vertical_resolution(disp)) {
		m->ignore_size_chg = 1;
		lv_display_set_resolution(disp, lw, lh);
		m->ignore_size_chg = 0;
		// The driver made new buffers but, in DIRECT mode, left fb_act on the old one (freed)
		// until the next flush: an EXPOSED in between copied from freed memory at the new
		// size (a crash in Mesa while resizing, 2026-11-29). Point it at the new buffer;
		// the frame is drawn at once below, as the driver does after its own resize
		m->fb_act = m->fb1;
	}
	SDL_RenderSetLogicalSize(m->renderer, (int)lw, (int)lh);
	if (G_WIN[i].fit != NULL)
		G_WIN[i].fit(disp, lw, lh, G_WIN[i].user);
	lv_obj_invalidate(lv_display_get_screen_active(disp));
	lv_refr_now(disp);	/* the new size drawn before any EXPOSED shows the buffer */
}

// The window or its pixels no longer the size it was fitted at. SIZE_CHANGED alone was
// not enough: on some desktops (Wayland, SDL2 on SDL3 through sdl2-compat) a maximise
// or resize came without it, SDL scaled the old display into the new window and the
// window showed black sides with the menu moved in (2026-11-29)
static bool size_moved(int i)
{
	SDL_Window *win = window_of(G_WIN[i].disp);
	SDL_Renderer *r = lv_sdl_window_get_renderer(G_WIN[i].disp);
	int ww;
	int wh;
	int pw;
	int ph;

	if (win == NULL || r == NULL)
		return false;
	SDL_GetWindowSize(win, &ww, &wh);
	if (ww != G_WIN[i].fit_ww || wh != G_WIN[i].fit_wh)
		return true;
	if (SDL_GetRendererOutputSize(r, &pw, &ph) != 0)
		return false;
	return pw != G_WIN[i].fit_pw || ph != G_WIN[i].fit_ph;
}

void ui_sdl_process(void)
{
	for (int i = 0; i < C_WINDOWS; i++) {
		if (G_WIN[i].disp != NULL && (G_WIN[i].pending || size_moved(i))) {
			G_WIN[i].pending = false;
			fit_window(i);
		}
	}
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
		for (int i = 0; i < C_WINDOWS; i++) {
			if (G_WIN[i].disp == disp) {
				w = (int)G_WIN[i].w;
				h = (int)G_WIN[i].h;
			}
		}
	}
	if (w > 0 && h > 0)
		SDL_SetWindowSize(win, w, h);
}
