// SPDX-License-Identifier: GPL-3.0-or-later
//
// Resizable windows. Each display has a design size (the RS-BA1 layout). A window of
// another shape gets a display of its own shape at the scale the design size allows
// (the design size fills it one way, the other way grows) and the window lays itself out
// again for the new size: the panels fill the window, no black bars. With more pixels than
// points it is drawn for every pixel (ui_hidpi.c); with fewer, SDL scales the picture down
// (SDL_RenderSetLogicalSize, which maps the pointer back in both cases).
//
// LVGL's SDL driver answers its own SDL_WINDOWEVENT_RESIZED with the window's pixel size
// as the resolution (the layout would sit in a corner, unscaled): that event is dropped;
// SIZE_CHANGED (which SDL's renderer follows) is kept and handled here, in the main loop.
// A resolution set from outside makes the driver size the window to it in pixels; its
// flag against that (ignore_size_chg) is private to lv_sdl_window.c, so the driver's
// structure of LVGL 9.2.2 is mirrored below and checked against the display before use.
//

#include "ui/ui_sdl.h"

#include <dlfcn.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

// The X11 window handles (WM_TRANSIENT_FOR, ui_sdl_owned) where the X11 headers are
#if defined(__has_include)
#if __has_include(<X11/Xlib.h>)
#include <SDL_syswm.h>
#if defined(SDL_VIDEO_DRIVER_X11)
#define C_HAVE_X11	1
#endif
#endif
#endif
#ifndef C_HAVE_X11
#define C_HAVE_X11	0
#endif

#include "app/log.h"
#include "ui/ui_hidpi.h"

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

#define C_WINDOWS	10	/* main, two scopes, audio scope, FreeDV, memory, CW decoder, D-STAR */
#define C_GROW_MAX	3	/* a display grows to 3x its design size at most, either way */

static struct {
	lv_display_t *disp;
	uint32_t id;
	int32_t w;
	int32_t h;
	void (*fit)(lv_display_t *disp, int32_t w, int32_t h, void *user);
	void *user;
	bool pending;
	bool exposed;		/* to be shown again (ui_hidpi) */
	int fit_ww;		/* the window (points) and its pixels when last fitted */
	int fit_wh;
	int fit_pw;
	int fit_ph;
} G_WIN[C_WINDOWS];

//
// The window icon: 64 x 64, libx6100_app's launcher icon (Android) larger: the S meter
// (white scale, red above S9, white needle) over a strip of waterfall on a dark rounded
// tile. Drawn here in the icon's 108 x 108 space (the tile 20-88), 4 x 4 samples a pixel,
// so no image file is needed (2026-11-29; was a blue power button)
//

#define C_ICON		64
#define C_ICON_SS	4
#define C_ICON_PI	3.14159265f

struct icon_px {
	float r;
	float g;
	float b;
	float a;
};

static void icon_over(struct icon_px *d, uint32_t rgb)
{
	d->r = (float)((rgb >> 16) & 0xff) / 255.0f;
	d->g = (float)((rgb >> 8) & 0xff) / 255.0f;
	d->b = (float)(rgb & 0xff) / 255.0f;
	d->a = 1.0f;
}

// Distance from a point to a segment
static float icon_seg(float x, float y, float ax, float ay, float bx, float by)
{
	const float vx = bx - ax;
	const float vy = by - ay;
	float t = ((x - ax) * vx + (y - ay) * vy) / (vx * vx + vy * vy);

	t = t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
	return hypotf(x - ax - t * vx, y - ay - t * vy);
}

// Distance from a point to an arc round (cx, cy), radius r, from angle a0 to a1
// (degrees, counter-clockwise, y up), with round ends
static float icon_arc(float x, float y, float cx, float cy, float r, float a0, float a1)
{
	const float d2r = C_ICON_PI / 180.0f;
	const float a = atan2f(cy - y, x - cx) / d2r;
	const float d0 = hypotf(x - cx - r * cosf(a0 * d2r), y - cy + r * sinf(a0 * d2r));
	const float d1 = hypotf(x - cx - r * cosf(a1 * d2r), y - cy + r * sinf(a1 * d2r));

	if (a >= fminf(a0, a1) && a <= fmaxf(a0, a1))
		return fabsf(hypotf(x - cx, y - cy) - r);
	return fminf(d0, d1);
}

// One sample in the 108 x 108 space
static struct icon_px icon_sample(float x, float y)
{
	static const struct {
		float x;
		float w;
		uint32_t rgb;
	} C_LINES[] = {
		{ 33.0f, 3.0f, 0x1e6fd8 }, { 45.0f, 2.0f, 0x22d3ee }, { 53.0f, 4.0f, 0xfde047 },
		{ 64.0f, 2.0f, 0x1e6fd8 }, { 73.0f, 3.0f, 0x22d3ee },
	};
	const float r2d = 180.0f / C_ICON_PI;
	const float cx = 54.0f;
	const float cy = 68.0f;		/* the pivot */
	const float s9 = atan2f(74.0f - 45.02f, 61.76f - 54.0f) * r2d;
	const float s0 = atan2f(74.0f - 59.0f, 28.0f - 54.0f) * r2d;
	struct icon_px p = { 0.0f, 0.0f, 0.0f, 0.0f };
	const float qx = x < 32.0f ? 32.0f : x > 76.0f ? 76.0f : x;
	const float qy = y < 32.0f ? 32.0f : y > 76.0f ? 76.0f : y;

	// The tile, corners rounded 12
	if (x < 20.0f || x > 88.0f || y < 20.0f || y > 88.0f || hypotf(x - qx, y - qy) > 12.0f)
		return p;
	icon_over(&p, 0x0a1420);

	// The waterfall strip
	if (x >= 27.0f && x <= 81.0f && y >= 74.0f && y <= 84.0f) {
		icon_over(&p, 0x0a1a6e);
		for (size_t i = 0; i < sizeof(C_LINES) / sizeof(C_LINES[0]); i++) {
			if (x >= C_LINES[i].x && x <= C_LINES[i].x + C_LINES[i].w)
				icon_over(&p, C_LINES[i].rgb);
		}
	}

	// The scale to S9 white, beyond it red; the ticks; the needle and its pivot
	if (icon_arc(x, y, cx, cy, 30.0f, s9, s0) <= 2.0f)
		icon_over(&p, 0xf0f0f0);
	if (icon_arc(x, y, cx, cy, 30.0f, 180.0f - s0, s9) <= 3.0f)
		icon_over(&p, 0xe02828);
	if (icon_seg(x, y, 30.67f, 44.67f, 27.84f, 41.84f) <= 1.25f ||
			icon_seg(x, y, 42.71f, 36.99f, 41.35f, 33.23f) <= 1.25f ||
			icon_seg(x, y, 56.88f, 35.13f, 57.23f, 31.14f) <= 1.25f)
		icon_over(&p, 0xf0f0f0);
	if (icon_seg(x, y, cx, cy, 68.37f, 37.19f) <= 1.5f || hypotf(x - cx, y - cy) <= 3.5f)
		icon_over(&p, 0xffffff);
	return p;
}

static uint32_t icon_px(int x, int y)
{
	const float step = 68.0f / C_ICON;
	float r = 0.0f;
	float g = 0.0f;
	float b = 0.0f;
	float a = 0.0f;

	for (int j = 0; j < C_ICON_SS; j++) {
		for (int i = 0; i < C_ICON_SS; i++) {
			const struct icon_px p = icon_sample(20.0f + ((float)x + ((float)i + 0.5f) / C_ICON_SS) * step,
				20.0f + ((float)y + ((float)j + 0.5f) / C_ICON_SS) * step);

			r += p.r * p.a;
			g += p.g * p.a;
			b += p.b * p.a;
			a += p.a;
		}
	}
	if (a <= 0.0f)
		return 0;	/* transparent */
	return ((uint32_t)lroundf(a / (C_ICON_SS * C_ICON_SS) * 255.0f) << 24) |
		((uint32_t)lroundf(r / a * 255.0f) << 16) |
		((uint32_t)lroundf(g / a * 255.0f) << 8) |
		(uint32_t)lroundf(b / a * 255.0f);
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

static bool G_TRACE;	/* --trace */

void ui_sdl_set_trace(bool on)
{
	G_TRACE = on;
}

bool ui_sdl_trace(void)
{
	return G_TRACE;
}

//
// The scope and CW decoder windows belong to the main window: the desktop keeps them above
// it (a click on the main window, Connect, sank them under it) and not above other
// programs, as RS-BA1's. SDL_SetWindowModalFor sets only that (X11 WM_TRANSIENT_FOR,
// the Wayland parent) on SDL2 itself; sdl2-compat (2.32.50 and up, SDL3 underneath)
// makes the window modal as well, which could block the main window: not there
//

static SDL_Window *G_OWNER;

void ui_sdl_set_owner(SDL_Window *main_window)
{
	G_OWNER = main_window;
}

// On X11 (SDL2 or sdl2-compat alike): WM_TRANSIENT_FOR set straight, with the libX11
// SDL has loaded (looked up, not linked: wfba2 needs no X11 library of its own)
static bool owned_x11(SDL_Window *w)
{
#if C_HAVE_X11
	typedef int (*set_transient_fn)(Display *, Window, Window);
	typedef int (*flush_fn)(Display *);
	SDL_SysWMinfo child;
	SDL_SysWMinfo owner;
	set_transient_fn set_transient;
	flush_fn flush;
	void *lib;

	SDL_VERSION(&child.version);
	SDL_VERSION(&owner.version);
	if (!SDL_GetWindowWMInfo(w, &child) || !SDL_GetWindowWMInfo(G_OWNER, &owner) ||
			child.subsystem != SDL_SYSWM_X11 || owner.subsystem != SDL_SYSWM_X11)
		return false;
	lib = dlopen("libX11.so.6", RTLD_LAZY);
	if (lib == NULL)
		return false;
	*(void **)&set_transient = dlsym(lib, "XSetTransientForHint");
	*(void **)&flush = dlsym(lib, "XFlush");
	if (set_transient == NULL || flush == NULL)
		return false;
	set_transient(child.info.x11.display, child.info.x11.window, owner.info.x11.window);
	flush(child.info.x11.display);
	return true;
#else
	(void)w;
	return false;
#endif
}

void ui_sdl_owned(SDL_Window *w)
{
	SDL_version v;

	if (w == NULL || G_OWNER == NULL || w == G_OWNER)
		return;
	if (owned_x11(w))
		return;

	// Not X11 (Wayland): SDL2 itself sets the parent; sdl2-compat would make it modal
	SDL_GetVersion(&v);
	if (v.major != 2 || (v.minor == 32 && v.patch >= 50) || v.minor > 32) {
		if (G_TRACE)
			log_msg("trace: window owner not set (SDL %u.%u.%u, not X11)", (unsigned int)v.major,
				(unsigned int)v.minor, (unsigned int)v.patch);
		return;
	}
	if (SDL_SetWindowModalFor(w, G_OWNER) != 0 && G_TRACE)
		log_msg("trace: window owner not set: %s", SDL_GetError());
}

// An X display wfba2 can reach: DISPLAY set and, for a local one (":0", ":1.0"), its
// socket there (XWayland or an X server running); a remote one (host:10) is trusted
static bool x11_there(const char **why)
{
	const char *d = getenv("DISPLAY");
	char sock[64];
	int n = 0;

	if (d == NULL || d[0] == '\0') {
		*why = "DISPLAY not set";
		return false;
	}
	if (d[0] != ':')
		return true;
	n = atoi(d + 1);
	snprintf(sock, sizeof(sock), "/tmp/.X11-unix/X%d", n);
	if (access(sock, F_OK) != 0) {
		*why = "no X server socket for DISPLAY";
		return false;
	}
	return true;
}

//
// X11 when it is there (XWayland on a Wayland desktop): only X11 lets a program place its
// windows and keep the scope windows above the main one. A video driver the user set
// stays (dummy for --shot, offscreen, kmsdrm), except wayland, which the desktop often
// sets for every program. SDL2 reads SDL_VIDEODRIVER, SDL3 (sdl2-compat) SDL_VIDEO_DRIVER
//

static void choose_video_driver(void)
{
	const char *set = getenv("SDL_VIDEODRIVER");
	const char *set3 = getenv("SDL_VIDEO_DRIVER");
	const char *why = "";

	if (set == NULL || set[0] == '\0')
		set = set3;
#ifdef __APPLE__
	/* macOS windows are native (cocoa): an XQuartz DISPLAY must not force x11 */
	if (set != NULL && set[0] != '\0') {
		log_msg("video driver %s as set (SDL_VIDEODRIVER)", set);
		return;
	}
	log_msg("macOS: the video driver is left to SDL (cocoa)");
	return;
#endif
	if (set != NULL && set[0] != '\0' && strcasecmp(set, "wayland") != 0) {
		log_msg("video driver %s as set (SDL_VIDEODRIVER)", set);
		return;
	}
	if (!x11_there(&why)) {
		log_msg("no X11 (%s): the video driver is left to SDL; under Wayland the windows' "
			"saved places are not used", why);
		return;
	}
	setenv("SDL_VIDEODRIVER", "x11", 1);
	setenv("SDL_VIDEO_DRIVER", "x11", 1);
	log_msg("video driver x11 (DISPLAY %s)%s", getenv("DISPLAY"),
		set != NULL && set[0] != '\0' ? ", instead of wayland" : "");
}

void ui_sdl_init(void)
{
	choose_video_driver();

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
	ui_hidpi_off(disp);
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
	// Covered and seen again: the driver would show its own picture, in points
	if (ev->window.event == SDL_WINDOWEVENT_EXPOSED || ev->window.event == SDL_WINDOWEVENT_TAKE_FOCUS) {
		for (int i = 0; i < C_WINDOWS; i++) {
			if (G_WIN[i].disp != NULL && G_WIN[i].id == ev->window.windowID && ui_hidpi_active(G_WIN[i].disp)) {
				G_WIN[i].exposed = true;
				return true;
			}
		}
	}
	return ev->window.event == SDL_WINDOWEVENT_RESIZED;
}

// How the display's picture of lw x lh points gets onto the window's pixels. As many
// pixels as points: as they are. More (a Retina screen, a scaled desktop, a window made
// larger): drawn for every pixel (ui_hidpi.c, 2027-01-01), sharp at any size. Fewer, or no
// memory for that: the picture in points scaled by SDL, smoothed unless a point is a whole
// number of pixels. Set again after every new resolution: the driver then has a new texture
static const char *set_scaling(int i, int32_t lw, int32_t lh)
{
	lv_display_t *disp = G_WIN[i].disp;
	struct lv_sdl_window_mirror *m = mirror_of(disp);
	int pw = G_WIN[i].fit_pw;
	int ph = G_WIN[i].fit_ph;
	double kx = (double)pw / lw;
	double ky = (double)ph / lh;
	const bool whole = pw >= lw && pw % lw == 0 && ph == pw / lw * lh;

	if (pw == lw && ph == lh) {
		ui_hidpi_off(disp);
	} else {
		// The display has the window's shape to a pixel or so, both ways fill it; not where
		// it may not grow as far as the window (fit_window): bars there
		if (fabs(kx - ky) > 0.01 * kx) {
			kx = ky = kx < ky ? kx : ky;
			pw = (int)lround(lw * kx);
			ph = (int)lround(lh * ky);
		}
		if (kx > 1.0 && ky > 1.0 && ui_hidpi_on(disp, m->renderer, pw, ph, kx, ky))
			return "drawn in pixels";
		ui_hidpi_off(disp);
	}
	if (m->texture != NULL)
		SDL_SetTextureScaleMode(m->texture, whole ? SDL_ScaleModeNearest : SDL_ScaleModeLinear);
	return whole ? "whole pixels" : "smoothed";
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
	const char *how;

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
	how = set_scaling(i, lw, lh);
	if (G_TRACE)
		log_msg("trace: window %u %dx%d, pixels %dx%d, display %dx%d, %s", (unsigned int)G_WIN[i].id, ww, wh,
			G_WIN[i].fit_pw, G_WIN[i].fit_ph, (int)lw, (int)lh, how);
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
			G_WIN[i].exposed = false;
			fit_window(i);
		} else if (G_WIN[i].disp != NULL && G_WIN[i].exposed) {
			G_WIN[i].exposed = false;
			ui_hidpi_present(G_WIN[i].disp);
		}
	}
}

// The pointer device of a window's display (each window has its own)
static lv_indev_t *pointer_of(uint32_t window_id)
{
	lv_display_t *disp = NULL;

	for (int i = 0; i < C_WINDOWS; i++) {
		if (G_WIN[i].disp != NULL && G_WIN[i].id == window_id)
			disp = G_WIN[i].disp;
	}
	if (disp == NULL)
		return NULL;
	for (lv_indev_t *in = lv_indev_get_next(NULL); in != NULL; in = lv_indev_get_next(in)) {
		if (lv_indev_get_type(in) == LV_INDEV_TYPE_POINTER && lv_indev_get_display(in) == disp)
			return in;
	}
	return NULL;
}

// Where the pointer is on the display: as LVGL has it from the motion events, so the
// wheel acts where a click would. The wheel event's own position is in window
// coordinates on one SDL and already in display coordinates on another (SDL2 on SDL3
// through sdl2-compat): converted again it landed up and to the left, over the MAIN
// or RIT dial in the LCD's SUB half, and tuned SUB (2026-11-29)
void ui_sdl_to_design(uint32_t window_id, int32_t *x, int32_t *y)
{
	lv_indev_t *in = pointer_of(window_id);
	const int32_t ex = *x;
	const int32_t ey = *y;

	if (in != NULL) {
		lv_point_t p;

		lv_indev_get_point(in, &p);
		*x = p.x;
		*y = p.y;
	} else {
		SDL_Window *win = SDL_GetWindowFromID(window_id);
		SDL_Renderer *r = win != NULL ? SDL_GetRenderer(win) : NULL;
		float lx;
		float ly;

		if (r == NULL)
			return;
		SDL_RenderWindowToLogical(r, (int)ex, (int)ey, &lx, &ly);
		*x = (int32_t)lx;
		*y = (int32_t)ly;
	}
	if (G_TRACE)
		log_msg("trace: wheel window %u, event at %d,%d, display at %d,%d (%s)", (unsigned int)window_id,
			(int)ex, (int)ey, (int)*x, (int)*y, in != NULL ? "pointer" : "converted");
}

// The wheel over a slider steps it (about 1 % of its range a notch, as a drag would:
// VALUE_CHANGED); over a table it scrolls three rows (2026-12-11)
static lv_obj_t *G_WHEELED;		/* the slider last stepped, and when */
static uint32_t G_WHEELED_AT;

bool ui_sdl_wheel_recent(const lv_obj_t *o)
{
	return o != NULL && o == G_WHEELED && lv_tick_elaps(G_WHEELED_AT) < 1000;
}

bool ui_sdl_wheel_widget(uint32_t window_id, int dy)
{
	lv_indev_t *in = pointer_of(window_id);
	lv_display_t *disp = in != NULL ? lv_indev_get_display(in) : NULL;
	lv_obj_t *o = NULL;
	lv_point_t p;

	if (disp == NULL)
		return false;
	lv_indev_get_point(in, &p);
	o = lv_indev_search_obj(lv_display_get_layer_top(disp), &p);
	if (o == NULL)
		o = lv_indev_search_obj(lv_display_get_screen_active(disp), &p);
	for (; o != NULL; o = lv_obj_get_parent(o)) {
		if (lv_obj_has_state(o, LV_STATE_DISABLED))
			return false;
		if (lv_obj_check_type(o, &lv_slider_class)) {
			const int32_t lo = lv_slider_get_min_value(o);
			const int32_t hi = lv_slider_get_max_value(o);
			const int32_t step = (hi - lo + 99) / 100 > 0 ? (hi - lo + 99) / 100 : 1;
			int32_t v = lv_slider_get_value(o) + dy * step;

			v = v < lo ? lo : v > hi ? hi : v;
			if (v != lv_slider_get_value(o)) {
				lv_slider_set_value(o, v, LV_ANIM_OFF);
				G_WHEELED = o;
				G_WHEELED_AT = lv_tick_get();
				lv_obj_send_event(o, LV_EVENT_VALUE_CHANGED, NULL);
			}
			return true;
		}
		// An open dropdown's list (2026-12-22: the Memory window's MODE list did not scroll
		// on the wheel; it is on the top layer, found first)
		if (lv_obj_check_type(o, &lv_dropdownlist_class)) {
			const int32_t row = lv_font_get_line_height(lv_obj_get_style_text_font(o, LV_PART_MAIN)) + 8;

			lv_obj_scroll_by_bounded(o, 0, dy * row, LV_ANIM_OFF);
			return true;
		}
		if (lv_obj_check_type(o, &lv_table_class)) {
			const int32_t row = lv_font_get_line_height(lv_obj_get_style_text_font(o, LV_PART_ITEMS)) + 6;

			lv_obj_scroll_by_bounded(o, 0, dy * 3 * row, LV_ANIM_OFF);
			return true;
		}
	}
	return false;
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
