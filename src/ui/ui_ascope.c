// SPDX-License-Identifier: GPL-3.0-or-later
//
// The audio scope window. See ui_ascope.h.
//

#include "ui/ui_ascope.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app/afft.h"
#include "app/rxtap.h"
#include "ui/ui_sdl.h"
#include "ui/ui_theme.h"
#include "ui/ui_widgets.h"

#define C_HEAD_H	34
#define C_PAD		8
#define C_AXIS_H	16		/* the frequency labels between spectrum and waterfall */
#define C_AXIS_N	7		/* labels: 0, a sixth of the span, ... the span */
#define C_FPS		20		/* spectra a second */
#define C_PLOT_MAX	2048		/* the widest plot (pixels) */

#define C_BG		0xff000000u
#define C_GRID		0xff2a2a2au
#define C_FILL		0xff1f5fb0u
#define C_LINE		0xffffff80u

static const int C_SPANS[] = { 1000, 2000, 3000, 4000, 6000, 12000 };
static const int C_AVGS[] = { 1, 2, 4, 8 };
static const int C_RANGES[] = { 60, 80, 100, 120 };

static struct {
	bool open;
	lv_display_t *disp;
	uint32_t win_id;
	lv_indev_t *mouse;
	int32_t w;			/* the display's size (it scales, ui_sdl) */
	int32_t h;

	//
	// Widgets
	//
	lv_obj_t *btn_rx[2];		/* MAIN / SUB */
	lv_obj_t *btn_span;
	lv_obj_t *btn_avg;
	lv_obj_t *btn_ref;
	lv_obj_t *btn_range;
	lv_obj_t *peak;			/* the strongest tone */
	lv_obj_t *note;			/* why nothing is shown */
	lv_obj_t *spec;			/* canvases */
	lv_obj_t *wf;
	lv_obj_t *axis[C_AXIS_N];

	//
	// Plot buffers (ARGB8888)
	//
	uint32_t *spec_px;
	uint32_t *wf_px;
	int plot_w;
	int spec_h;
	int wf_h;

	//
	// Spectrum
	//
	struct afft fft;
	uint32_t frames_drawn;
} G;

static struct prefs_ascope *G_SET;
static void (*G_CHANGED)(void);
static struct prefs_ascope G_DEFAULT = { 0, PREFS_ASCOPE_SPAN_DEF, 2, PREFS_ASCOPE_REF_DEF, PREFS_ASCOPE_RANGE_DEF };
static uint32_t G_PALETTE[256];

void ui_ascope_settings(struct prefs_ascope *set, void (*changed)(void))
{
	G_SET = set;
	G_CHANGED = changed;
}

static struct prefs_ascope *set(void)
{
	return G_SET != NULL ? G_SET : &G_DEFAULT;
}

static void changed(void)
{
	if (G_CHANGED != NULL)
		G_CHANGED();
}

//
// The waterfall's colours: dark blue to cyan, yellow, red and white
//

static void build_palette(void)
{
	static const uint32_t C_STOPS[] = { 0x000008, 0x0a1e78, 0x1450e6, 0x1ec8ff, 0xffe040, 0xff3020, 0xffffff };
	const int n = (int)(sizeof(C_STOPS) / sizeof(C_STOPS[0])) - 1;

	for (int i = 0; i < 256; i++) {
		const int seg = i * n / 256;
		const int t = i * n % 256;
		const uint32_t a = C_STOPS[seg];
		const uint32_t b = C_STOPS[seg + 1];
		uint32_t p = 0xff000000u;

		for (int sh = 0; sh <= 16; sh += 8) {
			const int ca = (int)((a >> sh) & 0xffu);
			const int cb = (int)((b >> sh) & 0xffu);

			p |= (uint32_t)(ca + (cb - ca) * t / 256) << sh;
		}
		G_PALETTE[i] = p;
	}
}

//
// The span in use: the setting, but not past half the sample rate
//

static int span_hz(void)
{
	const int nyq = (int)(G.fft.rate / 2);
	int s = set()->span_hz;

	if (nyq > 0 && s > nyq)
		s = nyq;
	return s > 0 ? s : PREFS_ASCOPE_SPAN_DEF;
}

static void khz_text(int hz, char *out, size_t size)
{
	if (hz >= 1000 && hz % 1000 == 0)
		snprintf(out, size, "%dk", hz / 1000);
	else if (hz >= 1000)
		snprintf(out, size, "%d.%dk", hz / 1000, (hz % 1000) / 100);
	else
		snprintf(out, size, "%d", hz);
}

static void button_text(lv_obj_t *btn, const char *text)
{
	lv_obj_t *l = lv_obj_get_child(btn, 0);

	if (l != NULL && strcmp(lv_label_get_text(l), text) != 0)
		lv_label_set_text(l, text);
}

static void show_settings(void)
{
	const struct prefs_ascope *s = set();
	char t[32];
	char k[16];

	for (int i = 0; i < 2; i++)
		ui_button_set_led(G.btn_rx[i], s->rx == i);
	khz_text(span_hz(), k, sizeof(k));
	snprintf(t, sizeof(t), "SPAN %s", k);
	button_text(G.btn_span, t);
	if (s->avg <= 1)
		snprintf(t, sizeof(t), "AVG OFF");
	else
		snprintf(t, sizeof(t), "AVG %d", s->avg);
	button_text(G.btn_avg, t);
	snprintf(t, sizeof(t), "REF %d dB", s->ref_db);
	button_text(G.btn_ref, t);
	snprintf(t, sizeof(t), "RANGE %d", s->range_db);
	button_text(G.btn_range, t);
	for (int i = 0; i < C_AXIS_N; i++) {
		khz_text(span_hz() * i / (C_AXIS_N - 1), k, sizeof(k));
		lv_label_set_text(G.axis[i], k);
	}
}

//
// Drawing
//

static void clear_plot(void)
{
	const size_t ns = (size_t)G.plot_w * (size_t)G.spec_h;
	const size_t nw = (size_t)G.plot_w * (size_t)G.wf_h;

	for (size_t i = 0; i < ns; i++)
		G.spec_px[i] = C_BG;
	for (size_t i = 0; i < nw; i++)
		G.wf_px[i] = G_PALETTE[0];
	lv_obj_invalidate(G.spec);
	lv_obj_invalidate(G.wf);
}

// The level of a column (dBFS) for the pixels x .. x + 1 of the span
static float column_db(int x)
{
	const float hz_px = (float)span_hz() / (float)G.plot_w;

	return afft_db_at(&G.fft, (float)x * hz_px, (float)(x + 1) * hz_px);
}

static void draw(void)
{
	const struct prefs_ascope *s = set();
	const int W = G.plot_w;
	const int H = G.spec_h;
	const float top = (float)s->ref_db;
	const float range = (float)s->range_db;
	const int span = span_hz();
	int grid_hz = span / (C_AXIS_N - 1);

	if (grid_hz < 1)
		grid_hz = 1;

	// Background and grid: a line every 10 dB, one at each axis label
	for (int i = 0; i < W * H; i++)
		G.spec_px[i] = C_BG;
	for (int db = 10; (float)db < range; db += 10) {
		const int y = (int)((float)db * (float)(H - 1) / range);

		for (int x = 0; x < W; x++)
			G.spec_px[y * W + x] = C_GRID;
	}
	for (int i = 1; i < C_AXIS_N - 1; i++) {
		const int x = i * (W - 1) / (C_AXIS_N - 1);

		for (int y = 0; y < H; y++)
			G.spec_px[y * W + x] = C_GRID;
	}

	// The spectrum, filled, with its line; the waterfall a row down, the new row on top
	memmove(G.wf_px + W, G.wf_px, (size_t)W * (size_t)(G.wf_h - 1) * sizeof(uint32_t));
	for (int x = 0; x < W; x++) {
		const float db = column_db(x);
		float lvl = (db - (top - range)) / range;	/* 0 bottom .. 1 top */
		int y;

		if (lvl < 0.0f)
			lvl = 0.0f;
		if (lvl > 1.0f)
			lvl = 1.0f;
		y = H - 1 - (int)(lvl * (float)(H - 1));
		for (int yy = y + 1; yy < H; yy++)
			G.spec_px[yy * W + x] = C_FILL;
		G.spec_px[y * W + x] = C_LINE;
		G.wf_px[x] = G_PALETTE[(int)(lvl * 255.0f)];
	}
	lv_obj_invalidate(G.spec);
	lv_obj_invalidate(G.wf);
}

//
// Layout: the header across, the spectrum, the axis labels, the waterfall
//

static void layout(void)
{
	const int x0 = C_PAD;
	const int y0 = C_HEAD_H;
	const int pw = G.plot_w;

	lv_obj_set_pos(G.spec, x0, y0);
	lv_obj_set_pos(G.wf, x0, y0 + G.spec_h + C_AXIS_H);
	for (int i = 0; i < C_AXIS_N; i++) {
		const int x = x0 + i * (pw - 1) / (C_AXIS_N - 1);

		lv_obj_set_pos(G.axis[i], i == 0 ? x : i == C_AXIS_N - 1 ? x - 40 : x - 20, y0 + G.spec_h + 2);
	}
	lv_obj_set_x(G.peak, G.w - 150 - C_PAD);
	lv_obj_set_pos(G.note, x0, y0 + G.spec_h / 2 - 8);
	lv_obj_set_width(G.note, pw);
}

// The display resized (ui_sdl): new plot buffers for the new size
static void ascope_fit(lv_display_t *disp, int32_t w, int32_t h, void *user)
{
	int pw = (int)w - 2 * C_PAD;
	const int body = (int)h - C_HEAD_H - C_AXIS_H - C_PAD;
	int sh = body * 45 / 100;
	int wh = body - sh;
	uint32_t *sp;
	uint32_t *wp;

	(void)disp;
	(void)user;
	G.w = w;
	G.h = h;
	if (pw > C_PLOT_MAX)
		pw = C_PLOT_MAX;
	if (pw < 100)
		pw = 100;
	if (sh < 40)
		sh = 40;
	if (wh < 40)
		wh = 40;
	if (pw != G.plot_w || sh != G.spec_h || wh != G.wf_h) {
		sp = malloc((size_t)pw * (size_t)sh * sizeof(uint32_t));
		wp = malloc((size_t)pw * (size_t)wh * sizeof(uint32_t));
		if (sp == NULL || wp == NULL) {
			free(sp);
			free(wp);
			return;		/* the old size stays */
		}
		lv_canvas_set_buffer(G.spec, sp, pw, sh, LV_COLOR_FORMAT_ARGB8888);
		lv_canvas_set_buffer(G.wf, wp, pw, wh, LV_COLOR_FORMAT_ARGB8888);
		free(G.spec_px);
		free(G.wf_px);
		G.spec_px = sp;
		G.wf_px = wp;
		G.plot_w = pw;
		G.spec_h = sh;
		G.wf_h = wh;
		clear_plot();
	}
	layout();
}

//
// Buttons: each steps its setting round
//

static int next_in(const int *list, size_t n, int cur)
{
	for (size_t i = 0; i < n; i++)
		if (list[i] == cur)
			return list[(i + 1) % n];
	return list[0];
}

static void on_rx(lv_event_t *e)
{
	const int rx = (int)(intptr_t)lv_event_get_user_data(e);

	if (rx == set()->rx)
		return;
	set()->rx = rx;
	afft_reset(&G.fft);
	clear_plot();
	show_settings();
	changed();
}

static void on_span(lv_event_t *e)
{
	struct prefs_ascope *s = set();
	const int nyq = (int)(G.fft.rate / 2);

	(void)e;
	s->span_hz = next_in(C_SPANS, sizeof(C_SPANS) / sizeof(C_SPANS[0]), span_hz());
	if (nyq > 0 && s->span_hz > nyq)
		s->span_hz = C_SPANS[0];	/* round again below the rate's limit */
	clear_plot();
	show_settings();
	changed();
}

static void on_avg(lv_event_t *e)
{
	struct prefs_ascope *s = set();

	(void)e;
	s->avg = next_in(C_AVGS, sizeof(C_AVGS) / sizeof(C_AVGS[0]), s->avg);
	afft_set_avg(&G.fft, s->avg);
	show_settings();
	changed();
}

static void on_ref(lv_event_t *e)
{
	struct prefs_ascope *s = set();

	(void)e;
	s->ref_db = s->ref_db <= -60 ? 0 : s->ref_db - 10;	/* 0, -10 ... -60, round */
	show_settings();
	changed();
}

static void on_range(lv_event_t *e)
{
	struct prefs_ascope *s = set();

	(void)e;
	s->range_db = next_in(C_RANGES, sizeof(C_RANGES) / sizeof(C_RANGES[0]), s->range_db);
	show_settings();
	changed();
}

//
// Window
//

static lv_obj_t *canvas(lv_obj_t *scr)
{
	lv_obj_t *c = lv_canvas_create(scr);

	lv_obj_remove_flag(c, LV_OBJ_FLAG_CLICKABLE);
	return c;
}

static void build(lv_obj_t *scr)
{
	G.btn_rx[0] = ui_button(scr, C_PAD, 6, 60, 22, "MAIN", true);
	G.btn_rx[1] = ui_button(scr, C_PAD + 64, 6, 60, 22, "SUB", true);
	for (int i = 0; i < 2; i++)
		ui_button_on_click(G.btn_rx[i], on_rx, (void *)(intptr_t)i);
	G.btn_span = ui_button(scr, 144, 6, 86, 22, "SPAN", false);
	ui_button_on_click(G.btn_span, on_span, NULL);
	G.btn_avg = ui_button(scr, 234, 6, 70, 22, "AVG", false);
	ui_button_on_click(G.btn_avg, on_avg, NULL);
	G.btn_ref = ui_button(scr, 308, 6, 86, 22, "REF", false);
	ui_button_on_click(G.btn_ref, on_ref, NULL);
	G.btn_range = ui_button(scr, 398, 6, 86, 22, "RANGE", false);
	ui_button_on_click(G.btn_range, on_range, NULL);
	G.peak = ui_text(scr, 0, 9, "", UI_F_TEXT, UI_C_LCD_TEXT);
	lv_obj_set_width(G.peak, 150);
	lv_obj_set_style_text_align(G.peak, LV_TEXT_ALIGN_RIGHT, 0);

	G.spec = canvas(scr);
	G.wf = canvas(scr);
	for (int i = 0; i < C_AXIS_N; i++) {
		G.axis[i] = ui_text(scr, 0, 0, "", UI_F_SMALL, UI_C_LCD_SCALE);
		lv_obj_set_width(G.axis[i], i == 0 ? 40 : 40);
		lv_obj_set_style_text_align(G.axis[i], i == 0 ? LV_TEXT_ALIGN_LEFT :
			i == C_AXIS_N - 1 ? LV_TEXT_ALIGN_RIGHT : LV_TEXT_ALIGN_CENTER, 0);
	}
	G.note = ui_text(scr, 0, 0, "", UI_F_TEXT, UI_C_LCD_DIM);
	lv_obj_set_style_text_align(G.note, LV_TEXT_ALIGN_CENTER, 0);
}

bool ui_ascope_open(void)
{
	SDL_Window *sw;
	lv_obj_t *scr;

	if (G.open)
		return true;
	memset(&G, 0, sizeof(G));
	if (G_PALETTE[0] == 0)
		build_palette();
	G.disp = lv_sdl_window_create(UI_ASCOPE_W, UI_ASCOPE_H);
	if (G.disp == NULL)
		return false;
	G.open = true;
	lv_sdl_window_set_title(G.disp, "Audio Scope");
	sw = SDL_RenderGetWindow(lv_sdl_window_get_renderer(G.disp));
	G.win_id = sw != NULL ? SDL_GetWindowID(sw) : 0;
	ui_sdl_owned(sw);	/* above the main window */

	// Its own pointer, as a scope window
	G.mouse = lv_sdl_mouse_create();
	if (G.mouse != NULL)
		lv_indev_set_display(G.mouse, G.disp);

	scr = lv_display_get_screen_active(G.disp);
	lv_obj_set_style_bg_color(scr, lv_color_hex(UI_C_LCD_BG), 0);
	lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
	lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
	build(scr);
	G.fft.avg_n = set()->avg;
	ascope_fit(G.disp, UI_ASCOPE_W, UI_ASCOPE_H, NULL);
	ui_sdl_scalable(G.disp, UI_ASCOPE_W, UI_ASCOPE_H, ascope_fit, NULL);
	show_settings();
	return true;
}

void ui_ascope_close(void)
{
	if (!G.open)
		return;
	if (G.mouse != NULL)
		lv_indev_delete(G.mouse);
	ui_sdl_forget(G.disp);
	lv_display_delete(G.disp);	/* the SDL window and the screen go with it */
	free(G.spec_px);
	free(G.wf_px);
	memset(&G, 0, sizeof(G));
}

bool ui_ascope_is_open(void)
{
	return G.open;
}

bool ui_ascope_window(uint32_t sdl_window_id)
{
	return G.open && sdl_window_id != 0 && sdl_window_id == G.win_id;
}

bool ui_ascope_position(int *x, int *y)
{
	SDL_Window *sw = G.open ? SDL_GetWindowFromID(G.win_id) : NULL;

	if (sw == NULL)
		return false;
	SDL_GetWindowPosition(sw, x, y);
	return true;
}

bool ui_ascope_size(int *w, int *h)
{
	if (!G.open)
		return false;
	ui_sdl_get_size(G.disp, w, h);
	return *w > 0 && *h > 0;
}

void ui_ascope_place(int x, int y, int w, int h)
{
	SDL_Window *sw = G.open ? SDL_GetWindowFromID(G.win_id) : NULL;

	if (sw == NULL)
		return;
	SDL_SetWindowPosition(sw, x, y);
	ui_sdl_set_size(G.disp, w, h);
}

//
// Every pass: the audio in, a new line for each new spectrum
//

void ui_ascope_update(const struct link_view *v)
{
	const bool two = v->connected && v->radio.receivers > 1;
	const uint32_t rate = v->connected ? rxtap_rate() : 0;
	const float *pcm;
	size_t n;
	float hz;
	float db;
	char t[48];

	if (!G.open)
		return;

	// One receiver: MAIN only
	lv_obj_update_flag(G.btn_rx[1], LV_OBJ_FLAG_HIDDEN, !two);
	if (!two && set()->rx != 0) {
		set()->rx = 0;
		afft_reset(&G.fft);
		show_settings();
	}

	if (rate != G.fft.rate) {
		G.fft.avg_n = set()->avg;
		afft_init(&G.fft, rate, C_FPS);
		G.frames_drawn = 0;
		clear_plot();
		show_settings();	/* the span may be limited by the rate */
	}
	n = rxtap_get(set()->rx, &pcm);
	if (rate != 0 && n > 0)
		afft_feed(&G.fft, pcm, n);
	if (G.fft.frames != G.frames_drawn) {
		G.frames_drawn = G.fft.frames;
		draw();
	}

	// The strongest tone in the span, and why nothing shows
	if (rate != 0 && afft_peak(&G.fft, 50.0f, (float)span_hz(), &hz, &db) && db > (float)(set()->ref_db - set()->range_db)) {
		snprintf(t, sizeof(t), "PEAK %d Hz  %d dB", (int)(hz + 0.5f), (int)(db - 0.5f));
		lv_label_set_text(G.peak, t);
	} else {
		lv_label_set_text(G.peak, "");
	}
	lv_label_set_text(G.note, !v->connected ? "not connected" : rate == 0 ? "no RX audio" : "");
}
