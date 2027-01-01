// SPDX-License-Identifier: GPL-3.0-or-later
//
// The audio scope window. See ui_ascope.h.
//

#include "ui/ui_ascope.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app/afft.h"
#include "app/rxtap.h"
#include "ui/ui_hidpi.h"
#include "ui/ui_sdl.h"
#include "ui/ui_theme.h"
#include "ui/ui_widgets.h"

#define C_HEAD_H	34
#define C_PAD		8
#define C_AXIS_H	16		/* the frequency labels between spectrum and waterfall */
#define C_AXIS_N	7		/* labels: 0, a sixth of the span, ... the span */
#define C_FPS		20		/* spectra a second */
#define C_PLOT_MAX	2048		/* the widest plot (pixels) */
#define C_HOLD_10S_MS	10000u
#define C_PANE_GAP	28		/* between MAIN's and SUB's pane */

// As the RF scope (ui_scope.c): background and grid
#define C_PX_BG		0xff000000u
#define C_PX_GRID	0xff3a3a3au

static const int C_SPANS[] = { 1000, 2000, 3000, 4000, 6000, 12000, 18000, 24000 };	/* 18k / 24k: WFM at 48 kHz */
static const int C_AVGS[] = { 1, 2, 4, 8 };
static const int C_RANGES[] = { 60, 80, 100, 120 };

// One spectrum with its waterfall: one in the window, or MAIN and SUB side by side on a
// two-receiver rig with dual watch on (2026-12-06)
struct pane {
	lv_obj_t *spec;			/* canvases */
	lv_obj_t *wf;
	lv_obj_t *axis[C_AXIS_N];
	lv_obj_t *title;		/* MAIN / SUB, with two panes */
	lv_obj_t *peak;			/* the strongest tone */
	uint32_t *spec_px;		/* ARGB8888 */
	struct ui_hidpi_pic spec_pic;	/* the spectrum in the screen's pixels, where it has more */
	float lvl[C_PLOT_MAX];		/* as drawn, 0 bottom .. 1 top */
	uint32_t *wf_px;
	int x0;
	int w;
	int rx;				/* 0 MAIN, 1 SUB */
	struct afft fft;
	uint32_t frames_drawn;
	float hold[C_PLOT_MAX];		/* max hold per column, 0 bottom .. 1 top */
	uint32_t hold_ms[C_PLOT_MAX];
};

static struct {
	bool open;
	lv_display_t *disp;
	uint32_t win_id;
	lv_indev_t *mouse;
	int32_t w;			/* the display's size (it scales, ui_sdl) */
	int32_t h;
	bool dual;			/* two panes */
	int spec_h;
	int wf_h;

	//
	// Widgets
	//
	lv_obj_t *btn_rx[3];		/* MAIN / SUB, with one pane; TX (2026-12-10) */
	bool tx_view;			/* the TX audio shown: TX picked, or keyed from wfba2 */
	lv_obj_t *btn_span;
	lv_obj_t *btn_avg;
	lv_obj_t *btn_ref;
	lv_obj_t *btn_range;
	lv_obj_t *note;			/* why nothing is shown */

	struct pane pane[2];
} G;

static struct prefs_ascope *G_SET;
static const struct prefs_scope *G_LOOK;
static void (*G_CHANGED)(void);
static struct prefs_ascope G_DEFAULT = { 0, PREFS_ASCOPE_SPAN_DEF, 2, PREFS_ASCOPE_REF_DEF, PREFS_ASCOPE_RANGE_DEF };
static struct prefs_scope G_DEFAULT_LOOK;
static uint32_t G_PALETTE[256];

void ui_ascope_settings(struct prefs_ascope *set, const struct prefs_scope *look, void (*changed)(void))
{
	G_SET = set;
	G_LOOK = look;
	G_CHANGED = changed;
}

static struct prefs_ascope *set(void)
{
	return G_SET != NULL ? G_SET : &G_DEFAULT;
}

// The look: the RF scope windows' SET (waveform, colours, max hold, waterfall peak)
static const struct prefs_scope *look(void)
{
	if (G_LOOK != NULL)
		return G_LOOK;
	if (G_DEFAULT_LOOK.color_fill == 0)
		prefs_scope_defaults(&G_DEFAULT_LOOK);
	return &G_DEFAULT_LOOK;
}

static void changed(void)
{
	if (G_CHANGED != NULL)
		G_CHANGED();
}

static uint32_t px(unsigned int rgb)
{
	return 0xff000000u | (rgb & 0xffffffu);
}

//
// The waterfall's colours: as the RF scope's
//

static void build_palette(void)
{
	static const uint32_t C_STOPS[] = { 0x000010, 0x0a1e78, 0x1450e6, 0x1ec8ff, 0xffffff };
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

static int span_hz(const struct pane *p)
{
	const int nyq = (int)(p->fft.rate / 2);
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

	// The source in view lit: TX while keyed from wfba2 too (2026-12-10)
	for (int i = 0; i < 3; i++)
		ui_button_set_led(G.btn_rx[i], G.tx_view ? i == 2 : s->rx == i);
	khz_text(span_hz(&G.pane[0]), k, sizeof(k));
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
	for (int n = 0; n < 2; n++) {
		for (int i = 0; i < C_AXIS_N; i++) {
			khz_text(span_hz(&G.pane[n]) * i / (C_AXIS_N - 1), k, sizeof(k));
			lv_label_set_text(G.pane[n].axis[i], k);
		}
	}
}

//
// Drawing
//

static void clear_pane(struct pane *p)
{
	const size_t ns = (size_t)p->w * (size_t)G.spec_h;
	const size_t nw = (size_t)p->w * (size_t)G.wf_h;

	ui_hidpi_pic_free(&p->spec_pic);	/* the canvas, enlarged, until the next spectrum */
	if (p->spec_px == NULL || p->wf_px == NULL)
		return;
	for (size_t i = 0; i < ns; i++)
		p->spec_px[i] = C_PX_BG;
	for (size_t i = 0; i < nw; i++)
		p->wf_px[i] = G_PALETTE[0];
	memset(p->hold, 0, sizeof(p->hold));
	lv_obj_invalidate(p->spec);
	lv_obj_invalidate(p->wf);
}

// The level of a column (0 bottom .. 1 top) for its share of the span
static float column_level(const struct pane *p, int x)
{
	const struct prefs_ascope *s = set();
	const float hz_px = (float)span_hz(p) / (float)p->w;
	const float db = afft_db_at(&p->fft, (float)x * hz_px, (float)(x + 1) * hz_px);
	float lvl = (db - (float)(s->ref_db - s->range_db)) / (float)s->range_db;

	if (lvl < 0.0f)
		lvl = 0.0f;
	if (lvl > 1.0f)
		lvl = 1.0f;
	return lvl;
}

static int level_y(float lvl, int h)
{
	return h - 1 - (int)(lvl * (float)(h - 1));
}

// A column's value at column at (a fraction where the picture has more pixels than columns)
static float between(const float *v, int n, double at)
{
	const int i = at <= 0.0 ? 0 : LV_MIN((int)at, n - 1);
	const float f = i + 1 < n && at > i ? (float)(at - i) : 0.0f;

	return f > 0.0f ? v[i] + f * (v[i + 1] - v[i]) : v[i];
}

// The spectrum of the pane's columns on a picture of W x H pixels, k to a point: 1 on the
// canvas itself. Above 1 (ui_hidpi) the curve runs on between the columns and lines are k thick
static void paint(const struct pane *p, uint32_t *out, int W, int H, double k)
{
	const struct prefs_scope *lk = look();
	const int t = k > 1.0 ? (int)lround(k) : 1;
	const bool fill = lk->waveform != PREFS_WAVE_LINE;
	const bool line = lk->waveform != PREFS_WAVE_FILL;
	const uint32_t c_fill = px(lk->color_fill);
	const uint32_t c_line = px(lk->color_line);
	const uint32_t c_peak = px(lk->color_peak);
	int prev = -1;

	// Background and grid: a line every 10 dB, one at each axis label
	for (int i = 0; i < W * H; i++)
		out[i] = C_PX_BG;
	for (int db = 10; db < set()->range_db; db += 10) {
		const int y = db * (H - 1) / set()->range_db;

		for (int i = 0; i < t && y + i < H; i++) {
			for (int x = 0; x < W; x++)
				out[(y + i) * W + x] = C_PX_GRID;
		}
	}
	for (int i = 1; i < C_AXIS_N - 1; i++) {
		const int x = i * (W - 1) / (C_AXIS_N - 1);

		for (int y = 0; y < H; y++) {
			for (int j = 0; j < t && x + j < W; j++)
				out[y * W + x + j] = C_PX_GRID;
		}
	}

	for (int x = 0; x < W; x++) {
		const double at = k > 1.0 ? (x + 0.5) * p->w / W - 0.5 : x;
		const int top = level_y(between(p->lvl, p->w, at), H);

		// Max hold behind (OFF / 10 s / ON), the waveform over it, its outline on top
		if (lk->max_hold != PREFS_HOLD_OFF) {
			for (int y = level_y(between(p->hold, p->w, at), H); y < H; y++)
				out[y * W + x] = c_peak;
		}
		if (fill) {
			for (int y = top; y < H; y++)
				out[y * W + x] = c_fill;
		}
		if (line) {
			const int from = prev < 0 ? top : (prev < top ? prev : top);
			const int to = LV_MIN((prev < 0 ? top : (prev < top ? top : prev)) + t - 1, H - 1);

			for (int y = from; y <= to; y++)
				out[y * W + x] = c_line;
		}
		prev = top;
	}
}

// A new spectrum: the grid, max hold, the waveform as the RF scope draws it (fill, line
// or both), and a waterfall row at the RF scope's peak level
static void draw(struct pane *p)
{
	const struct prefs_scope *lk = look();
	const int W = p->w;
	const int peak_grid = lk->wf_peak_grid >= 1 && lk->wf_peak_grid <= 10 ? lk->wf_peak_grid : 10;
	const uint32_t now = lv_tick_get();
	bool fresh;

	memmove(p->wf_px + W, p->wf_px, (size_t)W * (size_t)(G.wf_h - 1) * sizeof(uint32_t));
	for (int x = 0; x < W; x++) {
		const float lvl = column_level(p, x);
		float wl;

		p->lvl[x] = lvl;
		if (lk->max_hold != PREFS_HOLD_OFF &&
				(lvl >= p->hold[x] || (lk->max_hold == PREFS_HOLD_10S && now - p->hold_ms[x] > C_HOLD_10S_MS))) {
			p->hold[x] = lvl;
			p->hold_ms[x] = now;
		}

		// The waterfall's brightest colour at the peak grid line (tenths of the range)
		wl = lvl * 10.0f / (float)peak_grid;
		p->wf_px[x] = G_PALETTE[wl >= 1.0f ? 255 : (int)(wl * 255.0f)];
	}
	if (ui_hidpi_pic(&p->spec_pic, p->spec, &fresh))
		paint(p, p->spec_pic.px, p->spec_pic.w, p->spec_pic.h, p->spec_pic.k);
	else
		paint(p, p->spec_px, W, G.spec_h, 1.0);
	lv_obj_invalidate(p->spec);
	lv_obj_invalidate(p->wf);
}

//
// Layout: the header across; under it one pane, or MAIN and SUB side by side
//

static void layout_pane(struct pane *p, bool shown)
{
	const int y0 = C_HEAD_H;

	lv_obj_update_flag(p->spec, LV_OBJ_FLAG_HIDDEN, !shown);
	lv_obj_update_flag(p->wf, LV_OBJ_FLAG_HIDDEN, !shown);
	lv_obj_update_flag(p->peak, LV_OBJ_FLAG_HIDDEN, !shown);
	lv_obj_update_flag(p->title, LV_OBJ_FLAG_HIDDEN, !shown || !G.dual);
	for (int i = 0; i < C_AXIS_N; i++)
		lv_obj_update_flag(p->axis[i], LV_OBJ_FLAG_HIDDEN, !shown);
	if (!shown)
		return;
	lv_obj_set_pos(p->spec, p->x0, y0);
	lv_obj_set_pos(p->wf, p->x0, y0 + G.spec_h + C_AXIS_H);
	for (int i = 0; i < C_AXIS_N; i++) {
		const int x = p->x0 + i * (p->w - 1) / (C_AXIS_N - 1);

		lv_obj_set_pos(p->axis[i], i == 0 ? x : i == C_AXIS_N - 1 ? x - 40 : x - 20, y0 + G.spec_h + 2);
	}
	lv_obj_set_pos(p->title, p->x0 + 4, y0 + 2);
	lv_obj_set_pos(p->peak, p->x0 + p->w - 174, y0 + 2);
}

// New buffers for a pane's size; false when there is no memory (the old size stays)
static bool size_pane(struct pane *p, int w, int sh, int wh)
{
	uint32_t *sp;
	uint32_t *wp;

	if (p->spec_px != NULL && w == p->w && sh == G.spec_h && wh == G.wf_h)
		return true;
	sp = malloc((size_t)w * (size_t)sh * sizeof(uint32_t));
	wp = malloc((size_t)w * (size_t)wh * sizeof(uint32_t));
	if (sp == NULL || wp == NULL) {
		free(sp);
		free(wp);
		return false;
	}
	lv_canvas_set_buffer(p->spec, sp, w, sh, LV_COLOR_FORMAT_ARGB8888);
	lv_canvas_set_buffer(p->wf, wp, w, wh, LV_COLOR_FORMAT_ARGB8888);
	free(p->spec_px);
	free(p->wf_px);
	p->spec_px = sp;
	p->wf_px = wp;
	p->w = w;
	return true;
}

static void layout(void)
{
	const int panes = G.dual ? 2 : 1;
	const int body = (int)G.h - C_HEAD_H - C_AXIS_H - C_PAD;
	int pw = ((int)G.w - 2 * C_PAD - (panes - 1) * C_PANE_GAP) / panes;
	int sh = body * 45 / 100;
	int wh = body - sh;
	bool resized = false;

	if (pw > C_PLOT_MAX)
		pw = C_PLOT_MAX;
	if (pw < 100)
		pw = 100;
	if (sh < 40)
		sh = 40;
	if (wh < 40)
		wh = 40;
	for (int n = 0; n < panes; n++) {
		struct pane *p = &G.pane[n];
		const int old_w = p->w;

		if (!size_pane(p, pw, sh, wh))
			return;
		resized = resized || old_w != pw;
		p->x0 = C_PAD + n * (pw + C_PANE_GAP);
	}
	if (sh != G.spec_h || wh != G.wf_h)
		resized = true;
	G.spec_h = sh;
	G.wf_h = wh;
	if (resized) {
		for (int n = 0; n < panes; n++)
			clear_pane(&G.pane[n]);
	}
	for (int n = 0; n < 2; n++)
		layout_pane(&G.pane[n], n < panes);
	lv_obj_set_pos(G.note, C_PAD, C_HEAD_H + G.spec_h / 2 - 8);
	lv_obj_set_width(G.note, (int)G.w - 2 * C_PAD);
	for (int i = 0; i < 2; i++)
		lv_obj_update_flag(G.btn_rx[i], LV_OBJ_FLAG_HIDDEN, G.dual);	/* MAIN / SUB; TX stays */
}

static void ascope_fit(lv_display_t *disp, int32_t w, int32_t h, void *user)
{
	(void)disp;
	(void)user;
	G.w = w;
	G.h = h;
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

static void restart_panes(void)
{
	for (int n = 0; n < 2; n++) {
		afft_reset(&G.pane[n].fft);
		clear_pane(&G.pane[n]);
	}
}

static void on_rx(lv_event_t *e)
{
	const int rx = (int)(intptr_t)lv_event_get_user_data(e);

	if (rx == set()->rx)
		return;
	set()->rx = rx;
	restart_panes();
	show_settings();
	changed();
}

static void on_span(lv_event_t *e)
{
	struct prefs_ascope *s = set();
	const int nyq = (int)(G.pane[0].fft.rate / 2);

	(void)e;
	s->span_hz = next_in(C_SPANS, sizeof(C_SPANS) / sizeof(C_SPANS[0]), span_hz(&G.pane[0]));
	// Past the rate's limit: the whole of it once (8 kHz at 16 kHz), then round again
	if (nyq > 0 && s->span_hz > nyq)
		s->span_hz = span_hz(&G.pane[0]) < nyq ? nyq : C_SPANS[0];
	for (int n = 0; n < 2; n++)
		clear_pane(&G.pane[n]);
	show_settings();
	changed();
}

static void on_avg(lv_event_t *e)
{
	struct prefs_ascope *s = set();

	(void)e;
	s->avg = next_in(C_AVGS, sizeof(C_AVGS) / sizeof(C_AVGS[0]), s->avg);
	for (int n = 0; n < 2; n++)
		afft_set_avg(&G.pane[n].fft, s->avg);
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

static void build_pane(lv_obj_t *scr, struct pane *p, int rx)
{
	p->rx = rx;
	p->spec = canvas(scr);
	p->wf = canvas(scr);
	for (int i = 0; i < C_AXIS_N; i++) {
		p->axis[i] = ui_text(scr, 0, 0, "", UI_F_SMALL, UI_C_LCD_SCALE);
		lv_obj_set_width(p->axis[i], 40);
		lv_obj_set_style_text_align(p->axis[i], i == 0 ? LV_TEXT_ALIGN_LEFT :
			i == C_AXIS_N - 1 ? LV_TEXT_ALIGN_RIGHT : LV_TEXT_ALIGN_CENTER, 0);
	}
	// Over the spectrum (made after the canvas): the pane's receiver and its peak
	p->title = ui_text(scr, 0, 0, rx == 0 ? "MAIN" : "SUB", UI_F_TEXT, UI_C_LCD_TEXT);
	// Fixed cells, the numbers padded: the readout keeps its place as the peak moves
	// (2026-12-12: 70 Hz / 230 Hz shifted it)
	p->peak = ui_digits(scr, 0, 0, 170, UI_F_TEXT, UI_C_LCD_TEXT);
}

static void build(lv_obj_t *scr)
{
	G.btn_rx[0] = ui_button(scr, C_PAD, 6, 60, 22, "MAIN", true);
	G.btn_rx[1] = ui_button(scr, C_PAD + 64, 6, 60, 22, "SUB", true);
	G.btn_rx[2] = ui_button(scr, C_PAD + 128, 6, 48, 22, "TX", true);	/* libx6100_app addition 66 */
	for (int i = 0; i < 3; i++)
		ui_button_on_click(G.btn_rx[i], on_rx, (void *)(intptr_t)i);
	G.btn_span = ui_button(scr, 196, 6, 86, 22, "SPAN", false);
	ui_button_on_click(G.btn_span, on_span, NULL);
	G.btn_avg = ui_button(scr, 286, 6, 70, 22, "AVG", false);
	ui_button_on_click(G.btn_avg, on_avg, NULL);
	G.btn_ref = ui_button(scr, 360, 6, 86, 22, "REF", false);
	ui_button_on_click(G.btn_ref, on_ref, NULL);
	G.btn_range = ui_button(scr, 450, 6, 86, 22, "RANGE", false);
	ui_button_on_click(G.btn_range, on_range, NULL);

	for (int n = 0; n < 2; n++)
		build_pane(scr, &G.pane[n], n);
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
	for (int n = 0; n < 2; n++)
		G.pane[n].fft.avg_n = set()->avg;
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
	for (int n = 0; n < 2; n++) {
		ui_hidpi_pic_free(&G.pane[n].spec_pic);
		free(G.pane[n].spec_px);
		free(G.pane[n].wf_px);
	}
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

static void update_pane(struct pane *p, uint32_t rate)
{
	const float *pcm;
	size_t n;
	float hz;
	float db;
	char t[48];

	if (rate != p->fft.rate) {
		p->fft.avg_n = set()->avg;
		afft_init(&p->fft, rate, C_FPS);
		p->frames_drawn = 0;
		clear_pane(p);
		show_settings();	/* the span may be limited by the rate */
	}
	n = rxtap_get(p->rx, &pcm);
	if (rate != 0 && n > 0)
		afft_feed(&p->fft, pcm, n);
	if (p->fft.frames != p->frames_drawn) {
		p->frames_drawn = p->fft.frames;
		draw(p);
	}

	// The strongest tone in the span
	if (rate != 0 && afft_peak(&p->fft, 50.0f, (float)span_hz(p), &hz, &db) &&
			db > (float)(set()->ref_db - set()->range_db)) {
		snprintf(t, sizeof(t), "PEAK %5d Hz %4d dB", (int)(hz + 0.5f), (int)(db - 0.5f));
		ui_digits_set(p->peak, t);
	} else {
		ui_digits_set(p->peak, "");
	}
}

void ui_ascope_update(const struct link_view *v)
{
	const bool two = v->connected && v->radio.receivers > 1;
	// The TX audio (libx6100_app addition 66, 2026-12-10): while keyed from wfba2 by itself,
	// back at the unkey; with TX picked, the mic (and what goes out when keyed) all along
	const bool tx_view = v->connected && (v->ptt || set()->rx == RXTAP_TX);
	const bool dw = !tx_view && two && v->radio.dual_watch.valid && v->radio.dual_watch.value != 0 &&
		!v->radio.sub_off;
	const uint32_t rate = v->connected ? (tx_view ? rxtap_tx_rate() : rxtap_rate()) : 0;
	const float *pcm;

	if (!G.open)
		return;

	// One receiver: MAIN only (or TX). Dual watch on a two-receiver rig: MAIN and SUB side
	// by side; else the source chosen
	if (!two && set()->rx == 1) {
		set()->rx = 0;
		show_settings();
	}
	if (tx_view != G.tx_view) {
		G.tx_view = tx_view;
		restart_panes();
		show_settings();
	}
	if (dw != G.dual) {
		G.dual = dw;
		restart_panes();
		layout();
	}
	if (!dw)
		lv_obj_update_flag(G.btn_rx[1], LV_OBJ_FLAG_HIDDEN, !two);
	if (G.dual) {
		G.pane[0].rx = 0;
		G.pane[1].rx = 1;
	} else {
		const int src = tx_view ? RXTAP_TX : set()->rx;

		if (G.pane[0].rx != src) {
			G.pane[0].rx = src;
			restart_panes();
		}
	}

	update_pane(&G.pane[0], rate);
	if (G.dual)
		update_pane(&G.pane[1], rate);

	// Why nothing shows; with two panes, SUB without audio of its own (a 1ch codec)
	if (!v->connected)
		lv_label_set_text(G.note, "not connected");
	else if (rate == 0)
		lv_label_set_text(G.note, tx_view ? "no microphone (Option > Audio)" : "no RX audio");
	else if (G.dual && rxtap_get(1, &pcm) == 0 && G.pane[1].fft.frames == 0)
		lv_label_set_text(G.note, "SUB: no audio of its own (a 2ch RX codec in Connect Set)");
	else
		lv_label_set_text(G.note, "");
}
