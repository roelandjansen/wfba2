// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Spectrum Scope windows, as RS-BA1's.
//
// Layout, top to bottom (y):
//	  0- 24	header: ATT, M / S / T, HOLD, speed arrows, SPECTRUM SCOPE, the scope
//		mode, MAIN / SUB, the grid
//	 24- 42	edges: -50k / +50k in CENTER, the edge frequencies in FIX / SCROLL
//	 42-202	spectrum (one pixel per bin)
//	202-352	waterfall
//	352-370	frequency axis
//	372-420	bottom bar: ON, REF Level, VBW, Averaging, MAX HOLD CLEAR, SET
//
// Scope settings are per receiver: the scope receiver byte is MAIN (0) / SUB
// (1), as are radio_state.rx[].scope and the scope rows. The look (waveform type
// and colours, max hold, the waterfall's speed, peak colour level and marker, the
// marker position) is wfba2's, shared by both windows and set in the SET dialog.
// Averaging and max hold are done here (the rig has neither).
//
// Mouse: a click in the spectrum or waterfall sets the receiver to that frequency
// on the tuning step, the wheel there tunes it; the wheel over the edges, or a click
// on the left / right edge, makes the span narrower / wider; the wheel over REF, or a
// click on its left / right half, moves REF by 0.5 dB. The header's ATT, HOLD, speed
// and mode tags step those settings.
//

#include "ui/ui_scope.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL.h>
#include <lvgl.h>

#include "app/controls.h"
#include "app/scale.h"
#include "core/scope_follow.h"
#include "ui/ui_hidpi.h"
#include "ui/ui_theme.h"
#include "ui/ui_sdl.h"
#include "ui/ui_widgets.h"

#define C_PLOT_X	16
#define C_HEAD_H	24
#define C_EDGE_Y	24
#define C_EDGE_H	18
#define C_SPEC_Y	42
#define C_SPEC_H	160		/* at the design size; spectrum and waterfall share a taller window */
#define C_WF_H		150		/* at the design size; it grows with a taller window */
#define C_AXIS_H	20		/* the axis labels under the waterfall */
#define C_PLOT_MAX	3000		/* the widest plot: a window this wide (design scale) */
#define C_AXIS_N	5
#define C_GRID_X	10
#define C_GRID_Y	8
#define C_HOLD_10S_MS	10000u
#define C_TRIM_ROWS	5	/* rows with the same trailing zero run before it counts as no data */

//
// Colours (0xAARRGGBB, the LVGL ARGB8888 pixel; the waveform's come from the settings)
//

#define C_PX_BG		0xff000000u
#define C_PX_GRID	0xff3a3a3au
#define C_PX_GRID_MID	0xff5a5a5au
#define C_PX_MARKER	0xfff0f0f0u
#define C_PX_WF_MARKER	0xff806060u
#define C_PX_PB		0xff2e7d32u	/* the passband behind the waveform (libx6100_app's colour) */

#define C_HEAD_BG	0x101010
#define C_TAG_DIM	0x606060
#define C_TAG_TEXT	0xd8d8d8
#define C_TAG_ARROW	0x3ca0ff
#define C_MODE_BG	0x1c5fb0
#define C_RX_MAIN	0xc81e1e
#define C_RX_SUB	0x1e9a2e

static const char *const C_MODE_NAMES[] = { "CENTER", "FIX", "SCROLL-C", "SCROLL-F" };

struct scope_win {
	bool open;
	int ms;
	lv_display_t *disp;
	lv_indev_t *mouse;
	lv_indev_t *kbd;	/* the SET dialog's text fields */
	lv_group_t *group;
	uint32_t win_id;

	//
	// Plot
	//
	lv_obj_t *spec;
	lv_obj_t *wf;
	uint32_t *spec_px;
	struct ui_hidpi_pic spec_pic;		/* the spectrum in the screen's pixels, where it has more */
	uint32_t *wf_px;
	int plot_w;				/* the plot's width: the window's less the margins */
	int spec_h;				/* the spectrum's height */
	int wf_h;				/* the waterfall's height */
	uint8_t cur[C_PLOT_MAX];
	uint8_t peak[C_PLOT_MAX];
	uint32_t peak_ms[C_PLOT_MAX];	/* when the peak was set (10 s hold) */
	float avg[C_PLOT_MAX];
	bool have_row;
	bool avg_reset;
	uint32_t last_seq;
	uint32_t rows_taken;			/* for the waterfall speed */
	uint64_t low_hz;
	uint64_t high_hz;
	uint64_t vfo_hz;
	int marker_off_hz;			/* the marker's offset from the carrier */
	int pb_lo_hz;				/* the passband, offsets from the carrier (0 / 0: none) */
	int pb_hi_hz;
	bool centre_mode;			/* CENTER (or unknown): edges as offsets */
	struct scope_follow follow;		/* CENTER: the rows follow a tap at once (2026-12-19) */
	int64_t shift_hz;			/* drawn with: the rows' edges plus this */
	bool out_of_range;			/* the last row: the edges are outside the band */
	int amp_max;
	int data_w;				/* plot columns with data (the rest: the rig sent none) */
	size_t trim_last;			/* the trailing zero run's end in the last row */
	int trim_same;				/* rows in a row with that same end */
	lv_obj_t *nodata;			/* "no data" over that strip */

	//
	// Client-side
	//
	int avg_n;		/* 1 off, 2-4 */

	//
	// Rig scope settings as last shown
	//
	struct radio_scope_cfg cfg;
	bool scope_on;

	//
	// Header, edges, axis and bottom bar
	//
	lv_obj_t *att;
	lv_obj_t *mst[3];
	lv_obj_t *hold;
	lv_obj_t *speed;
	lv_obj_t *mode;
	lv_obj_t *grid;
	lv_obj_t *edge_lo;
	lv_obj_t *edge_hi;
	lv_obj_t *oor;
	lv_obj_t *axis[C_AXIS_N];
	lv_obj_t *on;
	lv_obj_t *head;		/* what moves or widens with the window (layout()) */
	lv_obj_t *title;
	lv_obj_t *rx_tag;
	lv_obj_t *bar;
	lv_obj_t *clear_btn;
	bool single_title;	/* titled "Spectrum Scope" (one receiver) */
	lv_obj_t *ref;
	lv_obj_t *vbw;
	lv_obj_t *avg_lbl;
	lv_obj_t *set_btn;
};

static struct scope_win G_SCOPE[2];
static uint32_t G_PALETTE[256];
static struct prefs_scope G_DEFAULTS;
static struct prefs_scope *G_SET;		/* the settings in use (the program's, else defaults) */

//
// The receiver a scope window shows: its own, but on a one scope rig with two receivers
// (IC-9700: the scope shows MAIN or SUB, the rig's choice; 2026-12-03) the one the rig's
// scope is on, so rows, settings and markers follow it
//

static int wrx(const struct scope_win *w)
{
	const int on = link_scope_on();

	return w->ms == 0 && on >= 0 ? on : w->ms;
}

static void (*G_SET_CLICK)(int main_sub);	/* SET pressed */
static void (*G_CHANGED)(void);		/* a setting kept in the settings changed (Averaging) */

//
// Text helpers: set only on change, so nothing redraws needlessly
//

static void set_text(lv_obj_t *label, const char *text)
{
	if (strcmp(lv_label_get_text(label), text) != 0)
		lv_label_set_text(label, text);
}

static void set_hidden(lv_obj_t *obj, bool hidden)
{
	if (hidden)
		lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
	else
		lv_obj_remove_flag(obj, LV_OBJ_FLAG_HIDDEN);
}

static const struct prefs_scope *settings(void)
{
	if (G_SET == NULL) {
		prefs_scope_defaults(&G_DEFAULTS);
		G_SET = &G_DEFAULTS;
	}
	return G_SET;
}

static uint32_t px(unsigned int rgb)
{
	return 0xff000000u | (rgb & 0xffffffu);
}

//
// Header tags: a framed label, lit (filled) or dim, clickable where it steps something
//

static lv_obj_t *head_tag(lv_obj_t *parent, int32_t x, int32_t w, const char *text)
{
	lv_obj_t *t = lv_label_create(parent);

	lv_obj_set_pos(t, x, 3);
	lv_obj_set_size(t, w, 18);
	lv_label_set_text(t, text);
	lv_obj_set_style_text_font(t, UI_F_TEXT, 0);
	lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_style_text_color(t, lv_color_hex(C_TAG_DIM), 0);
	lv_obj_set_style_pad_top(t, 2, 0);
	lv_obj_set_style_radius(t, 3, 0);
	lv_obj_set_style_border_width(t, 1, 0);
	lv_obj_set_style_border_color(t, lv_color_hex(0x3a3a3a), 0);
	lv_obj_set_style_bg_opa(t, LV_OPA_COVER, 0);
	lv_obj_set_style_bg_color(t, lv_color_hex(0x181818), 0);
	return t;
}

// A tag's look: lit with a fill colour (0: just bright text), or dim
static void tag_set(lv_obj_t *t, const char *text, bool lit, uint32_t fill)
{
	set_text(t, text);
	lv_obj_set_style_text_color(t, lv_color_hex(lit ? (fill != 0 ? 0xffffff : C_TAG_TEXT) : C_TAG_DIM), 0);
	lv_obj_set_style_bg_color(t, lv_color_hex(lit && fill != 0 ? fill : 0x181818), 0);
}

static void clickable(lv_obj_t *o, lv_event_cb_t cb, void *user)
{
	lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE);
	lv_obj_add_event_cb(o, cb, LV_EVENT_CLICKED, user);
}

//
// Waterfall colours, RS-BA1's: navy (the noise shows), blue, cyan, white over 0-255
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
// Drawing
//

static int level_y(int v, int amp, int h)
{
	if (v > amp)
		v = amp;
	if (v < 0)
		v = 0;
	return h - 1 - v * (h - 1) / amp;
}

// The same between two levels, for a picture in pixels
static int level_px(float v, int amp, int h)
{
	v = v > (float)amp ? (float)amp : (v < 0.0f ? 0.0f : v);
	return h - 1 - (int)(v * (float)(h - 1) / (float)amp + 0.5f);
}

// The edges as drawn: the rows' plus the CENTER shift (libx6100_app core/scope_follow,
// 2026-12-19: a tap moved the marker to the signal and back to the middle when the rig's
// rows of the new centre came; on the rig it stays in the middle and the spectrum moves)
static uint64_t lo_hz(const struct scope_win *w)
{
	return (uint64_t)((int64_t)w->low_hz + w->shift_hz);
}

static uint64_t hi_hz(const struct scope_win *w)
{
	return (uint64_t)((int64_t)w->high_hz + w->shift_hz);
}

// The row's column drawn at plot column x, -1 where the shift left none
static int row_x(const struct scope_win *w, int x)
{
	const int64_t span = (int64_t)(w->high_hz - w->low_hz);
	int64_t i = x;

	if (w->shift_hz != 0 && span > 0)
		i += w->shift_hz * w->plot_w / span;
	return i >= 0 && i < w->plot_w ? (int)i : -1;
}

static int marker_x(const struct scope_win *w)
{
	if (!w->have_row)
		return -1;
	return scale_scope_x(lo_hz(w), hi_hz(w), w->plot_w, (uint64_t)((int64_t)w->vfo_hz + w->marker_off_hz));
}


// A column for an offset from the carrier, held to -1 .. W (the passband may run past an edge)
static int pb_x(const struct scope_win *w, int off_hz)
{
	const int64_t hz = (int64_t)w->vfo_hz + off_hz;
	const int64_t span = (int64_t)(w->high_hz - w->low_hz);
	int64_t x;

	if (!w->have_row || span <= 0 || w->plot_w <= 0)
		return -1;
	x = (hz - (int64_t)lo_hz(w)) * w->plot_w / span;
	return x < -1 ? -1 : (x > w->plot_w ? w->plot_w : (int)x);
}

// The spectrum of the plot's columns on a picture of W x H pixels, k to a point: 1 on the
// canvas itself. Above 1 (ui_hidpi) the curve runs on between the columns and lines are k thick
static void paint_spectrum(const struct scope_win *w, uint32_t *out, int W, int H, double k)
{
	const struct prefs_scope *s = settings();
	const int pw = w->plot_w;
	const int t = k > 1.0 ? (int)lround(k) : 1;	/* a line's thickness */
	const int amp = w->amp_max > 0 ? w->amp_max : 200;
	const int marker = marker_x(w);
	const bool fill = s->waveform != PREFS_WAVE_LINE;
	const bool line = s->waveform != PREFS_WAVE_FILL;
	const uint32_t c_fill = px(s->color_fill);
	const uint32_t c_line = px(s->color_line);
	const uint32_t c_peak = px(s->color_peak);
	const int data_w = w->data_w > 0 && w->data_w < pw ? w->data_w : pw;
	const bool pb = w->pb_hi_hz > w->pb_lo_hz;
	const int pb_x0 = pb ? pb_x(w, w->pb_lo_hz) * W / pw : -1;
	const int pb_x1 = pb ? (pb_x(w, w->pb_hi_hz) + 1) * W / pw - 1 : -2;
	int prev = -1;

	for (int y = 0; y < H; y++) {
		uint32_t *row = out + (size_t)y * (size_t)W;
		const bool hline = y % (H / C_GRID_Y) < t;

		for (int x = 0; x < W; x++)
			row[x] = hline ? C_PX_GRID : (x >= pb_x0 && x <= pb_x1 ? C_PX_PB : C_PX_BG);	/* the passband behind */
		for (int g = 1; g < C_GRID_X; g++) {
			for (int i = 0; i < t; i++)
				row[g * W / C_GRID_X + i] = g == C_GRID_X / 2 ? C_PX_GRID_MID : C_PX_GRID;
		}
	}
	if (!w->have_row)
		return;

	for (int x = 0; x < W; x++) {
		// The column here and, above 1, its neighbour on this side with its share
		const double at = k > 1.0 ? (x + 0.5) * pw / W - 0.5 : x;
		const int c = k > 1.0 ? LV_CLAMP(0, (int)floor(at + 0.5), pw - 1) : x;
		const int r = row_x(w, c);
		const int c2 = at < c ? c - 1 : c + 1;
		const int r2 = k > 1.0 && c2 >= 0 && c2 < pw ? row_x(w, c2) : -1;
		const float f = r2 >= 0 && r2 < data_w ? (float)fabs(at - c) : 0.0f;
		int top;

		// Shifted off the row (CENTER, until the rig's rows of the new centre): empty
		if (r < 0) {
			prev = -1;
			continue;
		}
		top = k > 1.0 ? level_px(w->avg[r] + (f > 0.0f ? f * (w->avg[r2] - w->avg[r]) : 0.0f), amp, H) :
			level_y((int)(w->avg[r] + 0.5f), amp, H);

		// No data from the rig here: hatched, no waveform
		if (r >= data_w) {
			for (int y = 0; y < H; y++) {
				if ((x + y) % (8 * t) < t)
					out[(size_t)y * (size_t)W + (size_t)x] = C_PX_GRID;
			}
			continue;
		}

		// Max hold behind, the current waveform over it, its outline on top (joined to
		// the column before, so a steep edge is a line)
		if (s->max_hold != PREFS_HOLD_OFF) {
			const int ptop = k > 1.0 ? level_px((float)w->peak[r] + (f > 0.0f ?
				f * (float)(w->peak[r2] - w->peak[r]) : 0.0f), amp, H) : level_y(w->peak[r], amp, H);

			for (int y = ptop; y < H; y++)
				out[(size_t)y * (size_t)W + (size_t)x] = c_peak;
		}
		if (fill) {
			for (int y = top; y < H; y++)
				out[(size_t)y * (size_t)W + (size_t)x] = c_fill;
		}
		if (line) {
			const int from = prev < 0 ? top : (prev < top ? prev : top);
			const int to = LV_MIN((prev < 0 ? top : (prev < top ? top : prev)) + t - 1, H - 1);

			for (int y = from; y <= to; y++)
				out[(size_t)y * (size_t)W + (size_t)x] = c_line;
		}
		prev = top;
	}
	if (marker >= 0) {
		for (int y = 0; y < H; y++) {
			for (int i = 0; i < t && marker * W / pw + i < W; i++)
				out[(size_t)y * (size_t)W + (size_t)(marker * W / pw + i)] = C_PX_MARKER;
		}
	}
}

static void draw_spectrum(struct scope_win *w)
{
	const int data_w = w->data_w > 0 && w->data_w < w->plot_w ? w->data_w : w->plot_w;
	bool fresh;

	if (ui_hidpi_pic(&w->spec_pic, w->spec, &fresh))
		paint_spectrum(w, w->spec_pic.px, w->spec_pic.w, w->spec_pic.h, w->spec_pic.k);
	else
		paint_spectrum(w, w->spec_px, w->plot_w, w->spec_h, 1.0);
	// "no data" over the strip the rig sent nothing for, where it is wide enough
	if (w->nodata != NULL && w->have_row) {
		const bool show = w->plot_w - data_w >= 50;

		lv_obj_update_flag(w->nodata, LV_OBJ_FLAG_HIDDEN, !show);
		if (show)
			lv_obj_set_pos(w->nodata, C_PLOT_X + data_w + (w->plot_w - data_w) / 2 - 22,
				C_SPEC_Y + w->spec_h / 2 - 7);
	}
	lv_obj_invalidate(w->spec);
}

// One waterfall line, at the settings' speed (every 1st, 2nd or 4th row)
static void waterfall_push(struct scope_win *w)
{
	static const uint32_t C_EVERY[] = { 4, 2, 1 };	/* slow, mid, fast */
	const struct prefs_scope *s = settings();
	const int W = w->plot_w;
	const int amp = w->amp_max > 0 ? w->amp_max : 200;
	const int marker = s->wf_marker_autohide ? -1 : marker_x(w);

	if (w->rows_taken++ % C_EVERY[s->wf_speed] != 0)
		return;
	memmove(w->wf_px + W, w->wf_px, (size_t)W * (size_t)(w->wf_h - 1) * sizeof(uint32_t));
	for (int x = 0; x < W; x++)
		w->wf_px[x] = row_x(w, x) < 0 ? G_PALETTE[0] : G_PALETTE[scale_wf_level(w->cur[row_x(w, x)], amp, s->wf_peak_grid)];
	if (marker >= 0)
		w->wf_px[marker] = C_PX_WF_MARKER;
	lv_obj_invalidate(w->wf);
}

static void clear_plot(struct scope_win *w)
{
	const size_t n = (size_t)w->plot_w * (size_t)w->wf_h;

	w->have_row = false;
	w->avg_reset = true;
	w->last_seq = 0;
	memset(w->peak, 0, sizeof(w->peak));
	for (size_t i = 0; i < n; i++)
		w->wf_px[i] = G_PALETTE[0];
	lv_obj_invalidate(w->wf);
	draw_spectrum(w);
}

// CENTER mode (Scope Mode 0): only there the rows follow the VFO at once
static bool follow_centre(const struct scope_win *w)
{
	return w->cfg.mode.valid && w->cfg.mode.value == 0;
}

//
// One new row: resampled to the plot width, averaged, peaks kept (10 s, or until
// MAX HOLD CLEAR)
//

static void take_row(struct scope_win *w, const struct radio_scope_row *row)
{
	const int W = w->plot_w;
	const uint32_t now = lv_tick_get();
	const bool hold_10s = settings()->max_hold == PREFS_HOLD_10S;

	if (row->len == 0)
		return;
	scope_follow_row(&w->follow, follow_centre(w), row->low_hz, row->high_hz, now);
	if (row->low_hz != w->low_hz || row->high_hz != w->high_hz) {
		w->avg_reset = true;	/* new span or edges: old averages and peaks are elsewhere */
		memset(w->peak, 0, sizeof(w->peak));
	}
	for (int x = 0; x < W; x++)
		w->cur[x] = row->bins[(size_t)x * row->len / (size_t)W];
	// A trailing run of zero bins: no data there (the X6100 at its widest span: the same
	// run row after row). Only when the run keeps its length for C_TRIM_ROWS rows: on an
	// IC-9700 a quiet right edge read zero in some rows only, and the no-data area came
	// and went (2026-12-06)
	{
		const size_t n = scale_scope_data_len(row->bins, row->len);

		if (n == w->trim_last) {
			if (w->trim_same < C_TRIM_ROWS)
				w->trim_same++;
		} else {
			w->trim_last = n;
			w->trim_same = 0;
		}
		w->data_w = (int)((n < row->len && w->trim_same >= C_TRIM_ROWS ? n : row->len) * (size_t)W / row->len);
	}
	scale_average(w->avg, w->cur, (size_t)W, w->avg_n, w->avg_reset);
	w->avg_reset = false;
	for (int x = 0; x < W; x++) {
		if (w->cur[x] >= w->peak[x] || (hold_10s && now - w->peak_ms[x] > C_HOLD_10S_MS)) {
			w->peak[x] = w->cur[x];
			w->peak_ms[x] = now;
		}
	}
	w->low_hz = row->low_hz;
	w->high_hz = row->high_hz;
	w->have_row = true;
	waterfall_push(w);
}

//
// Labels
//

static void khz_text(int64_t hz, bool sign, char *out, size_t size)
{
	const int64_t a = hz < 0 ? -hz : hz;
	const char *s = hz < 0 ? "-" : (sign && hz > 0 ? "+" : "");

	if (a % 1000 == 0)
		snprintf(out, size, "%s%lldk", s, (long long)(a / 1000));
	else
		snprintf(out, size, "%s%lld.%lldk", s, (long long)(a / 1000), (long long)((a % 1000) / 100));
}

static void update_labels(struct scope_win *w)
{
	const uint64_t span = w->high_hz - w->low_hz;
	char t[48];
	char k[24];

	if (!w->have_row) {
		set_text(w->edge_lo, "---");
		set_text(w->edge_hi, "---");
		set_text(w->grid, "Grid ---");
		for (int i = 0; i < C_AXIS_N; i++)
			set_text(w->axis[i], "");
		return;
	}

	// Edges: the span either side in CENTER, the edge frequencies in FIX / SCROLL
	if (w->centre_mode) {
		khz_text(-(int64_t)(span / 2), true, k, sizeof(k));
		set_text(w->edge_lo, k);
		khz_text((int64_t)(span / 2), true, k, sizeof(k));
		set_text(w->edge_hi, k);
	} else {
		scale_edge_text(lo_hz(w), t, sizeof(t));
		set_text(w->edge_lo, t);
		scale_edge_text(hi_hz(w), t, sizeof(t));
		set_text(w->edge_hi, t);
	}
	khz_text((int64_t)(span / C_GRID_X), false, k, sizeof(k));
	snprintf(t, sizeof(t), "Grid %s/10dB", k);
	set_text(w->grid, t);

	// Axis: frequencies at the quarters
	for (int i = 0; i < C_AXIS_N; i++) {
		scale_axis_text(lo_hz(w) + span * (uint64_t)i / (C_AXIS_N - 1), span / (C_AXIS_N - 1), t, sizeof(t));
		set_text(w->axis[i], t);
	}
}

static void update_controls(struct scope_win *w, const struct radio_state *st, bool connected)
{
	const struct radio_scope_cfg *c = &st->rx[wrx(w)].scope;
	const bool tx = connected && st->transmit.valid && st->transmit.value != 0;
	const bool dual = connected && st->scope_dual.valid && st->scope_dual.value != 0;
	const int on_rx = connected && st->scope_rx.valid ? st->scope_rx.value : -1;
	char t[48];
	int v = 0;

	// ATT of this receiver
	if (connected && ctl_get(st, CTL_ATT, wrx(w), &v) && v > 0) {
		snprintf(t, sizeof(t), "ATT-%d", v);
		tag_set(w->att, t, true, 0);
	} else {
		tag_set(w->att, "ATT OFF", connected, 0);
	}

	// M / S / T: the scope shows MAIN, SUB, and TX. One receiver (IC-705, X6100): R / T,
	// "Spectrum Scope" and no MAIN tag, as RS-BA1
	if (connected && st->rig_valid && st->receivers < 2) {
		tag_set(w->mst[0], "R", !tx, 0);
		lv_obj_add_flag(w->mst[1], LV_OBJ_FLAG_HIDDEN);
		lv_obj_set_x(w->mst[2], 94);
		lv_obj_add_flag(w->rx_tag, LV_OBJ_FLAG_HIDDEN);
		if (!w->single_title) {
			lv_sdl_window_set_title(w->disp, "Spectrum Scope");
			w->single_title = true;
		}
	} else {
		tag_set(w->mst[0], "M", connected && (dual || on_rx == 0), 0);
		tag_set(w->mst[1], "S", connected && (dual || on_rx == 1), 0);
		lv_obj_remove_flag(w->mst[1], LV_OBJ_FLAG_HIDDEN);
		lv_obj_set_x(w->mst[2], 114);
		lv_obj_remove_flag(w->rx_tag, LV_OBJ_FLAG_HIDDEN);
		tag_set(w->rx_tag, wrx(w) == 0 ? "MAIN" : "SUB", true, wrx(w) == 0 ? C_RX_MAIN : C_RX_SUB);	/* one scope rig: the rig's choice */
		if (w->single_title) {
			lv_sdl_window_set_title(w->disp, w->ms == 0 ? "Spectrum Scope (MAIN)" : "Spectrum Scope (SUB)");
			w->single_title = false;
		}
	}
	tag_set(w->mst[2], "T", tx, 0);
	tag_set(w->hold, "HOLD", connected && c->hold.valid && c->hold.value != 0, 0);

	// Speed: three arrows fast, two mid, one slow
	{
		static const char *const C_ARROWS[] = {
			LV_SYMBOL_PLAY LV_SYMBOL_PLAY LV_SYMBOL_PLAY, LV_SYMBOL_PLAY LV_SYMBOL_PLAY, LV_SYMBOL_PLAY
		};
		const int sp = connected && c->speed.valid && c->speed.value >= 0 && c->speed.value <= 2 ? c->speed.value : 0;

		set_text(w->speed, C_ARROWS[sp]);
		lv_obj_set_style_text_color(w->speed, lv_color_hex(connected ? C_TAG_ARROW : C_TAG_DIM), 0);
	}

	if (connected && c->mode.valid && c->mode.value >= 0 && c->mode.value <= 3)
		tag_set(w->mode, C_MODE_NAMES[c->mode.value], true, C_MODE_BG);
	else
		tag_set(w->mode, "---", false, 0);
	w->centre_mode = !(connected && c->mode.valid && c->mode.value != 0);

	// Bottom bar
	ui_button_set_led(w->on, connected && st->scope_on.valid && st->scope_on.value != 0);
	if (connected && c->ref.valid) {
		scale_ref_text(c->ref.value, t, sizeof(t));
	} else {
		snprintf(t, sizeof(t), "---");
	}
	{
		char ref[64];

		snprintf(ref, sizeof(ref), "REF Level: %s", t);
		set_text(w->ref, ref);
	}
	set_text(w->vbw, connected && c->vbw.valid ? (c->vbw.value != 0 ? "VBW: WIDE" : "VBW: NAR") : "VBW: ---");
	if (w->avg_n <= 1)
		snprintf(t, sizeof(t), "Averaging: OFF");
	else
		snprintf(t, sizeof(t), "Averaging: %d", w->avg_n);
	set_text(w->avg_lbl, t);
}

//
// Controls: user data is the window
//

static struct scope_win *win_of(lv_event_t *e)
{
	return lv_event_get_user_data(e);
}

static void on_att(lv_event_t *e)
{
	link_control_press(CTL_ATT, wrx(win_of(e)));
}

static void on_hold(lv_event_t *e)
{
	struct scope_win *w = win_of(e);
	const struct radio_value *h = &w->cfg.hold;

	link_scope_set(wrx(w), "Scope Hold", h->valid && h->value != 0 ? 0 : 1);
}

static void on_speed(lv_event_t *e)
{
	struct scope_win *w = win_of(e);
	const struct radio_value *s = &w->cfg.speed;

	link_scope_set(wrx(w), "Scope Speed", s->valid ? (s->value + 1) % 3 : 1);
}

static void on_mode(lv_event_t *e)
{
	struct scope_win *w = win_of(e);
	const struct radio_value *m = &w->cfg.mode;

	link_scope_set(wrx(w), "Scope Mode", m->valid ? (m->value + 1) % 4 : 0);
}

// CENTER and SCROLL-C set the span; FIX and SCROLL-F the fixed edge (Scope Mode 0-3)
static bool span_mode(const struct scope_win *w)
{
	return !w->cfg.mode.valid || w->cfg.mode.value == 0 || w->cfg.mode.value == 2;
}

// The edge labels: in CENTER / SCROLL-C the span narrower / wider; in FIX and SCROLL-F
// the fixed edge down / up (a span set did nothing there, an IC-9700 in SCROLL-F,
// 2026-12-06)
static void on_edge(lv_event_t *e)
{
	struct scope_win *w = win_of(e);
	const int dir = lv_event_get_target(e) == w->edge_lo ? -1 : 1;

	if (span_mode(w))
		link_scope_span(wrx(w), dir);
	else
		link_scope_edge_step(wrx(w), dir);
}

// The Grid tag, as RS-BA1's: in CENTER / SCROLL-C the next span round, in FIX /
// SCROLL-F the next fixed edge round
static void on_grid(lv_event_t *e)
{
	struct scope_win *w = win_of(e);

	if (span_mode(w))
		link_scope_span_round(wrx(w));
	else
		link_scope_edge_step(wrx(w), 1);
}

static void on_on(lv_event_t *e)
{
	struct scope_win *w = win_of(e);

	link_scope_set(0, "Scope On/Off", w->scope_on ? 0 : 1);
}

static void ref_step(struct scope_win *w, int tenths)
{
	const struct radio_value *r = &w->cfg.ref;
	int v = (r->valid ? r->value : 0) + tenths;

	if (v < -300)
		v = -300;
	if (v > 300)
		v = 300;
	link_scope_set(wrx(w), "Scope Ref", v);
}

// A click on REF: its left half down, its right half up
static void on_ref(lv_event_t *e)
{
	struct scope_win *w = win_of(e);
	lv_indev_t *indev = lv_indev_active();
	lv_area_t a;
	lv_point_t p;

	if (indev == NULL)
		return;
	lv_indev_get_point(indev, &p);
	lv_obj_get_coords(w->ref, &a);
	ref_step(w, p.x < (a.x1 + a.x2) / 2 ? -5 : 5);
}

static void on_vbw(lv_event_t *e)
{
	struct scope_win *w = win_of(e);
	const struct radio_value *v = &w->cfg.vbw;

	link_scope_set(wrx(w), "Scope VBW", v->valid && v->value != 0 ? 0 : 1);
}

static void on_avg(lv_event_t *e)
{
	struct scope_win *w = win_of(e);

	// The rig's own Averaging (core addition 41): set there, one for the rig; both
	// windows show it as the rig reports it back
	if (link_has_command("Scope Averaging")) {
		link_scope_set(wrx(w), "Scope Averaging", w->avg_n >= 4 ? 0 : w->avg_n);
		return;
	}

	w->avg_n = w->avg_n >= 4 ? 1 : w->avg_n + 1;
	w->avg_reset = true;

	// wfba2's own (no rig setting): kept for the next time this window opens
	if (G_SET != NULL) {
		G_SET->avg[wrx(w)] = w->avg_n;
		if (G_CHANGED != NULL)
			G_CHANGED();
	}
}

static void on_clear(lv_event_t *e)
{
	struct scope_win *w = win_of(e);

	memset(w->peak, 0, sizeof(w->peak));
	draw_spectrum(w);
}

static void on_set(lv_event_t *e)
{
	if (G_SET_CLICK != NULL)
		G_SET_CLICK(win_of(e)->ms);
}

// A press in the spectrum or waterfall: that frequency, on the tuning step
static void on_plot_press(lv_event_t *e)
{
	struct scope_win *w = win_of(e);
	lv_obj_t *plot = lv_event_get_target(e);
	lv_indev_t *indev = lv_indev_active();
	lv_area_t a;
	lv_point_t p;
	uint64_t hz;

	if (indev == NULL || !w->have_row)
		return;
	lv_indev_get_point(indev, &p);
	lv_obj_get_coords(plot, &a);
	hz = scale_scope_freq(lo_hz(w), hi_hz(w), w->plot_w, p.x - a.x1);
	link_set_freq(wrx(w), scale_round_step(hz, link_get_step(wrx(w))));
}

//
// Building one window
//

static lv_obj_t *canvas(lv_obj_t *scr, struct scope_win *w, int32_t y, int32_t h, uint32_t *buf)
{
	lv_obj_t *c = lv_canvas_create(scr);

	lv_canvas_set_buffer(c, buf, w->plot_w, h, LV_COLOR_FORMAT_ARGB8888);
	lv_obj_set_pos(c, C_PLOT_X, y);
	lv_obj_add_flag(c, LV_OBJ_FLAG_CLICKABLE);
	lv_obj_add_event_cb(c, on_plot_press, LV_EVENT_PRESSED, w);
	return c;
}

static void build_header(lv_obj_t *scr, struct scope_win *w)
{
	lv_obj_t *head = ui_box(scr, 0, 0, UI_SCOPE_W, C_HEAD_H, C_HEAD_BG);

	w->head = head;
	lv_obj_t *rx;

	w->att = head_tag(head, 4, 64, "ATT OFF");
	clickable(w->att, on_att, w);
	w->mst[0] = head_tag(head, 74, 18, "M");
	w->mst[1] = head_tag(head, 94, 18, "S");
	w->mst[2] = head_tag(head, 114, 18, "T");
	w->hold = head_tag(head, 138, 44, "HOLD");
	clickable(w->hold, on_hold, w);
	w->speed = ui_text(head, 188, 4, LV_SYMBOL_PLAY, UI_F_SMALL, C_TAG_ARROW);
	lv_obj_set_width(w->speed, 40);
	lv_obj_set_style_pad_ver(w->speed, 3, 0);
	clickable(w->speed, on_speed, w);

	w->title = ui_text(head, 254, 3, "SPECTRUM  SCOPE", UI_F_BUTTON, UI_C_PANEL_TITLE);

	w->mode = head_tag(head, 452, 78, "---");
	clickable(w->mode, on_mode, w);
	rx = head_tag(head, 536, 50, w->ms == 0 ? "MAIN" : "SUB");
	w->rx_tag = rx;
	tag_set(rx, w->ms == 0 ? "MAIN" : "SUB", true, w->ms == 0 ? C_RX_MAIN : C_RX_SUB);
	w->grid = ui_text(head, 592, 5, "Grid ---", UI_F_TEXT, UI_C_LCD_TEXT);
	clickable(w->grid, on_grid, w);
}

static void build_edges_axis(lv_obj_t *scr, struct scope_win *w)
{
	w->edge_lo = ui_text(scr, C_PLOT_X - 2, C_EDGE_Y + 1, "---", UI_F_BUTTON, UI_C_LCD_TEXT);
	lv_obj_set_width(w->edge_lo, 120);
	clickable(w->edge_lo, on_edge, w);
	w->edge_hi = ui_text(scr, 0, C_EDGE_Y + 1, "---", UI_F_BUTTON, UI_C_LCD_TEXT);	/* placed by layout() */
	lv_obj_set_width(w->edge_hi, 120);
	lv_obj_set_style_text_align(w->edge_hi, LV_TEXT_ALIGN_RIGHT, 0);
	clickable(w->edge_hi, on_edge, w);

	w->oor = ui_text(scr, C_PLOT_X + 8, C_SPEC_Y + 6, "OUT OF RANGE", UI_F_BUTTON, UI_C_LCD_SCALE_HOT);
	lv_obj_add_flag(w->oor, LV_OBJ_FLAG_HIDDEN);

	for (int i = 0; i < C_AXIS_N; i++) {
		w->axis[i] = ui_text(scr, 0, 0, "", UI_F_TEXT, UI_C_LCD_TEXT);	/* placed by layout() */
		lv_obj_set_width(w->axis[i], 80);
		lv_obj_set_style_text_align(w->axis[i], i == 0 ? LV_TEXT_ALIGN_LEFT :
			(i == C_AXIS_N - 1 ? LV_TEXT_ALIGN_RIGHT : LV_TEXT_ALIGN_CENTER), 0);
	}
}

static void build_bar(lv_obj_t *scr, struct scope_win *w)
{
	lv_obj_t *bar = ui_box(scr, 0, 0, UI_SCOPE_W, 48, C_HEAD_BG);	/* placed by layout() */

	w->bar = bar;
	lv_obj_t *b;

	w->on = ui_button(bar, 8, 12, 54, 26, "ON", true);
	ui_button_on_click(w->on, on_on, w);

	w->ref = ui_text(bar, 76, 16, "REF Level: ---", UI_F_BUTTON, UI_C_LCD_TEXT);
	lv_obj_set_width(w->ref, 178);
	clickable(w->ref, on_ref, w);
	w->vbw = ui_text(bar, 262, 16, "VBW: ---", UI_F_BUTTON, UI_C_LCD_TEXT);
	lv_obj_set_width(w->vbw, 96);
	clickable(w->vbw, on_vbw, w);
	w->avg_lbl = ui_text(bar, 366, 16, "Averaging: OFF", UI_F_BUTTON, UI_C_LCD_TEXT);
	lv_obj_set_width(w->avg_lbl, 136);
	clickable(w->avg_lbl, on_avg, w);

	b = ui_button(bar, 512, 12, 130, 26, "MAX HOLD CLEAR", false);
	w->clear_btn = b;
	lv_obj_set_style_text_font(b, UI_F_TEXT, 0);
	ui_button_on_click(b, on_clear, w);
	w->set_btn = ui_button(bar, 650, 12, 62, 26, "SET", false);
	lv_obj_set_style_text_font(w->set_btn, UI_F_TEXT, 0);
	ui_button_on_click(w->set_btn, on_set, w);
}


//
// Window size: the plot as wide as the window, spectrum and waterfall as tall; the header and
// the bottom bar across, their right-hand parts kept at the right edge
//

static void layout(struct scope_win *w, int32_t sw, int32_t sh)
{
	const int32_t dx = sw - UI_SCOPE_W;
	const int32_t axis_y = C_SPEC_Y + w->spec_h + w->wf_h;
	const int32_t bar_y = axis_y + C_AXIS_H;

	lv_obj_set_width(w->head, sw);
	lv_obj_set_x(w->title, 254 + dx / 2);
	lv_obj_set_x(w->mode, 452 + dx);
	lv_obj_set_x(w->rx_tag, 536 + dx);
	lv_obj_set_x(w->grid, 592 + dx);
	lv_obj_set_x(w->edge_hi, C_PLOT_X + w->plot_w - 118);
	lv_obj_set_y(w->wf, C_SPEC_Y + w->spec_h);
	for (int i = 0; i < C_AXIS_N; i++) {
		const int32_t x = C_PLOT_X + i * (w->plot_w - 1) / (C_AXIS_N - 1);

		lv_obj_set_pos(w->axis[i], i == 0 ? x - 2 : (i == C_AXIS_N - 1 ? x - 78 : x - 40), axis_y + 1);
	}
	lv_obj_set_pos(w->bar, 0, bar_y);
	lv_obj_set_size(w->bar, sw, sh - bar_y);
	lv_obj_set_x(w->clear_btn, 512 + dx);
	lv_obj_set_x(w->set_btn, 650 + dx);
}

// The display resized (ui_sdl): new plot buffers for the new width and waterfall height
static void scope_fit(lv_display_t *disp, int32_t sw, int32_t sh, void *user)
{
	struct scope_win *w = user;
	int plot_w = (int)sw - (UI_SCOPE_W - UI_SCOPE_PLOT_W);
	// Extra height shared as at the design size: 160 spectrum to 150 waterfall
	const int extra = (int)(sh - UI_SCOPE_H);
	int spec_h = C_SPEC_H + extra * C_SPEC_H / (C_SPEC_H + C_WF_H);
	int wf_h = C_WF_H + extra - (spec_h - C_SPEC_H);
	uint32_t *spec;
	uint32_t *wf;

	if (plot_w > C_PLOT_MAX)
		plot_w = C_PLOT_MAX;
	if (plot_w < UI_SCOPE_PLOT_W / 2)
		plot_w = UI_SCOPE_PLOT_W / 2;
	if (spec_h < C_SPEC_H / 2)
		spec_h = C_SPEC_H / 2;
	if (wf_h < C_WF_H / 2)
		wf_h = C_WF_H / 2;
	if (plot_w != w->plot_w || spec_h != w->spec_h || wf_h != w->wf_h) {
		spec = malloc((size_t)plot_w * (size_t)spec_h * sizeof(uint32_t));
		wf = malloc((size_t)plot_w * (size_t)wf_h * sizeof(uint32_t));
		if (spec == NULL || wf == NULL) {
			free(spec);
			free(wf);
			return;		/* the old size stays */
		}
		lv_canvas_set_buffer(w->spec, spec, plot_w, spec_h, LV_COLOR_FORMAT_ARGB8888);
		lv_canvas_set_buffer(w->wf, wf, plot_w, wf_h, LV_COLOR_FORMAT_ARGB8888);
		free(w->spec_px);
		free(w->wf_px);
		w->spec_px = spec;
		w->wf_px = wf;
		w->plot_w = plot_w;
		w->spec_h = spec_h;
		w->wf_h = wf_h;
		memset(w->cur, 0, sizeof(w->cur));
		memset(w->avg, 0, sizeof(w->avg));
		clear_plot(w);		/* the waterfall starts again at the new width */
	} else if (ui_hidpi_active(disp)) {
		draw_spectrum(w);	/* other pixels, the same points */
	}
	layout(w, sw, sh);
}
//
// Settings
//

void ui_scope_settings(struct prefs_scope *s, void (*set_click)(int main_sub), void (*changed)(void))
{
	G_SET = s;
	G_SET_CLICK = set_click;
	G_CHANGED = changed;
}

void ui_scope_redraw(void)
{
	for (int i = 0; i < 2; i++) {
		if (G_SCOPE[i].open)
			draw_spectrum(&G_SCOPE[i]);
	}
}

lv_obj_t *ui_scope_screen(int main_sub)
{
	if (!ui_scope_is_open(main_sub))
		return NULL;
	return lv_display_get_screen_active(G_SCOPE[main_sub].disp);
}

//
// Windows
//

bool ui_scope_open(int main_sub)
{
	struct scope_win *w;
	SDL_Window *sw;
	lv_obj_t *scr;

	if (main_sub < 0 || main_sub > 1)
		return false;
	w = &G_SCOPE[main_sub];
	if (w->open)
		return true;
	if (G_PALETTE[255] == 0)
		build_palette();

	memset(w, 0, sizeof(*w));
	w->ms = main_sub;
	w->avg_n = settings()->avg[main_sub] >= 1 && settings()->avg[main_sub] <= 4 ? settings()->avg[main_sub] : 1;
	w->centre_mode = true;
	w->plot_w = UI_SCOPE_PLOT_W;
	w->wf_h = C_WF_H;
	w->spec_h = C_SPEC_H;
	w->spec_px = malloc((size_t)w->plot_w * (size_t)w->spec_h * sizeof(uint32_t));
	w->wf_px = malloc((size_t)w->plot_w * (size_t)w->wf_h * sizeof(uint32_t));
	w->disp = w->spec_px != NULL && w->wf_px != NULL ? lv_sdl_window_create(UI_SCOPE_W, UI_SCOPE_H) : NULL;
	if (w->disp == NULL) {
		free(w->spec_px);
		free(w->wf_px);
		memset(w, 0, sizeof(*w));
		return false;
	}
	lv_sdl_window_set_title(w->disp, main_sub == 0 ? "Spectrum Scope (MAIN)" : "Spectrum Scope (SUB)");
	ui_sdl_scalable(w->disp, UI_SCOPE_W, UI_SCOPE_H, scope_fit, w);
	sw = SDL_RenderGetWindow(lv_sdl_window_get_renderer(w->disp));
	w->win_id = sw != NULL ? SDL_GetWindowID(sw) : 0;
	ui_sdl_owned(sw);	/* above the main window */
	if (sw != NULL && main_sub == 1) {
		int x;
		int y;

		SDL_GetWindowPosition(sw, &x, &y);
		SDL_SetWindowPosition(sw, x + 40, y + 40);	/* not right on top of MAIN */
	}

	//
	// Its own pointer: LVGL's SDL mouse goes to the indev of the window's display
	//
	w->mouse = lv_sdl_mouse_create();
	if (w->mouse != NULL)
		lv_indev_set_display(w->mouse, w->disp);
	w->group = lv_group_create();
	w->kbd = lv_sdl_keyboard_create();
	if (w->kbd != NULL) {
		lv_indev_set_display(w->kbd, w->disp);
		lv_indev_set_group(w->kbd, w->group);
	}

	scr = lv_display_get_screen_active(w->disp);
	lv_obj_set_style_bg_color(scr, lv_color_hex(UI_C_LCD_BG), 0);
	lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
	lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);

	build_header(scr, w);
	build_edges_axis(scr, w);
	w->spec = canvas(scr, w, C_SPEC_Y, w->spec_h, w->spec_px);
	w->nodata = ui_text(scr, 0, 0, "no data", UI_F_TEXT, 0x9a9a9a);
	lv_obj_add_flag(w->nodata, LV_OBJ_FLAG_HIDDEN);
	w->wf = canvas(scr, w, C_SPEC_Y + w->spec_h, w->wf_h, w->wf_px);
	build_bar(scr, w);
	layout(w, UI_SCOPE_W, UI_SCOPE_H);

	w->open = true;
	clear_plot(w);
	update_labels(w);
	return true;
}

void ui_scope_close(int main_sub)
{
	struct scope_win *w;

	if (main_sub < 0 || main_sub > 1 || !G_SCOPE[main_sub].open)
		return;
	w = &G_SCOPE[main_sub];
	if (w->mouse != NULL)
		lv_indev_delete(w->mouse);
	if (w->kbd != NULL)
		lv_indev_delete(w->kbd);
	if (w->group != NULL)
		lv_group_delete(w->group);
	ui_hidpi_pic_free(&w->spec_pic);
	ui_sdl_forget(w->disp);
	lv_display_delete(w->disp);	/* the SDL window and the screen go with it */
	free(w->spec_px);
	free(w->wf_px);
	memset(w, 0, sizeof(*w));
}

bool ui_scope_is_open(int main_sub)
{
	return main_sub >= 0 && main_sub <= 1 && G_SCOPE[main_sub].open;
}

int ui_scope_window(uint32_t sdl_window_id)
{
	for (int i = 0; i < 2; i++) {
		if (G_SCOPE[i].open && G_SCOPE[i].win_id == sdl_window_id && sdl_window_id != 0)
			return i;
	}
	return -1;
}

//
// Data
//

// The marker's offset from the carrier: none in CENTER (the rig centres as its CENTER
// type says), the filter centre in FIX / SCROLL when the settings ask for it
static int marker_offset(const struct scope_win *w, const struct radio_state *st, const struct radio_rx *rx)
{
	int width = 0;

	if (w->centre_mode || settings()->marker != PREFS_MARKER_FILTER || !rx->mode[0].valid)
		return 0;
	if (st->rx[wrx(w)].filter_width.valid)
		width = st->rx[wrx(w)].filter_width.value;
	return scale_filter_centre(rx->mode[0].name, width);
}

static void update_one(struct scope_win *w, const struct link_view *v)
{
	const struct radio_state *st = &v->radio;
	struct radio_scope_row row;
	bool drawn = false;

	if (!v->connected) {
		if (w->have_row)
			clear_plot(w);
		memset(&w->cfg, 0, sizeof(w->cfg));
		scope_follow_reset(&w->follow);
		w->shift_hz = 0;
		w->scope_on = false;
		update_controls(w, st, false);
		update_labels(w);
		return;
	}

	w->cfg = st->rx[wrx(w)].scope;
	w->scope_on = st->scope_on.valid && st->scope_on.value != 0;

	// The rig's Averaging (0 off, 1-3: 2-4 sweeps): the label and wfba2's averaging of
	// the rows follow it
	if (st->scope_avg.valid && st->scope_avg.value >= 0 && st->scope_avg.value <= 3 &&
			st->scope_avg.value + 1 != w->avg_n) {
		w->avg_n = st->scope_avg.value + 1;
		w->avg_reset = true;
	}
	w->amp_max = st->amp_max;
	update_controls(w, st, true);
	if (st->receivers >= 2 || w->ms == 0) {
		const struct radio_rx *rx = &st->rx[link_rx_index(st, wrx(w))];
		const int off = marker_offset(w, st, rx);
		const int fw = st->rx[wrx(w)].filter_width.valid ? st->rx[wrx(w)].filter_width.value :
			(st->receivers < 2 && st->filter_width.valid ? st->filter_width.value : 0);
		int pb_lo = 0;
		int pb_hi = 0;

		// The passband (as libx6100_app's overlay, 2026-12-08): every mode, its filter width
		if (rx->mode[0].valid)
			scale_passband(rx->mode[0].name, fw, &pb_lo, &pb_hi);
		// CENTER: the rows follow a tap at once (core/scope_follow, 2026-12-19)
		if (rx->freq_valid[0])
			scope_follow_vfo(&w->follow, follow_centre(w), rx->freq_hz[0], lv_tick_get());
		if (rx->freq_valid[0] && (rx->freq_hz[0] != w->vfo_hz || off != w->marker_off_hz ||
				pb_lo != w->pb_lo_hz || pb_hi != w->pb_hi_hz)) {
			w->vfo_hz = rx->freq_hz[0];
			w->marker_off_hz = off;
			w->pb_lo_hz = pb_lo;
			w->pb_hi_hz = pb_hi;
			drawn = true;
		}
	}
	if (link_scope_row(wrx(w), &row) && row.valid && row.seq != w->last_seq) {
		w->last_seq = row.seq;
		w->out_of_range = row.oor;
		take_row(w, &row);
		drawn = true;
	}
	{
		const int64_t sh = scope_follow_shift(&w->follow, lv_tick_get());

		if (sh != w->shift_hz) {
			w->shift_hz = sh;
			drawn = true;
		}
	}
	set_hidden(w->oor, !(w->have_row && w->out_of_range));
	if (drawn)
		draw_spectrum(w);
	update_labels(w);
}

void ui_scope_update(const struct link_view *v)
{
	for (int i = 0; i < 2; i++) {
		if (G_SCOPE[i].open)
			update_one(&G_SCOPE[i], v);
	}
}

//
// Input
//

static bool over(lv_obj_t *o, int32_t x, int32_t y)
{
	lv_area_t a;

	lv_obj_get_coords(o, &a);
	return x >= a.x1 && x <= a.x2 && y >= a.y1 && y <= a.y2;
}

bool ui_scope_wheel(int main_sub, int32_t x, int32_t y, int dy)
{
	struct scope_win *w;

	if (!ui_scope_is_open(main_sub) || dy == 0)
		return false;
	w = &G_SCOPE[main_sub];
	if (over(w->ref, x, y)) {
		ref_step(w, dy > 0 ? 5 : -5);
		return true;
	}
	if (y >= C_EDGE_Y && y < C_EDGE_Y + C_EDGE_H) {
		link_scope_span(main_sub, dy > 0 ? 1 : -1);
		return true;
	}
	if (x < C_PLOT_X || x >= C_PLOT_X + w->plot_w || y < C_SPEC_Y || y >= C_SPEC_Y + w->spec_h + w->wf_h)
		return false;
	return link_tune(main_sub, dy) == 0;
}

//
// Window position
//

bool ui_scope_position(int main_sub, int *x, int *y)
{
	SDL_Window *sw;

	if (!ui_scope_is_open(main_sub))
		return false;
	sw = SDL_GetWindowFromID(G_SCOPE[main_sub].win_id);
	if (sw == NULL)
		return false;
	SDL_GetWindowPosition(sw, x, y);
	return true;
}

void ui_scope_move(int main_sub, int x, int y)
{
	SDL_Window *sw;

	if (!ui_scope_is_open(main_sub))
		return;
	sw = SDL_GetWindowFromID(G_SCOPE[main_sub].win_id);
	if (sw != NULL)
		SDL_SetWindowPosition(sw, x, y);
}

// The window's size (it scales the design size): kept in the settings with its place
bool ui_scope_size(int main_sub, int *w, int *h)
{
	if (!ui_scope_is_open(main_sub))
		return false;
	ui_sdl_get_size(G_SCOPE[main_sub].disp, w, h);
	return *w > 0 && *h > 0;
}

void ui_scope_resize(int main_sub, int w, int h)
{
	if (ui_scope_is_open(main_sub))
		ui_sdl_set_size(G_SCOPE[main_sub].disp, w, h);
}

lv_group_t *ui_scope_group(int main_sub)
{
	return ui_scope_is_open(main_sub) ? G_SCOPE[main_sub].group : NULL;
}
