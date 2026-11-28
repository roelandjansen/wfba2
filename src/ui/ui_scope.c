// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Spectrum Scope windows.
//
// Layout, top to bottom (y):
//	  0- 28	header: HOLD, speed, span, SPECTRUM SCOPE, scope mode, MAIN / SUB
//	 28- 44	edges: low edge, grid, high edge
//	 44-204	spectrum (one pixel per bin)
//	204-354	waterfall
//	354-370	frequency axis (kHz from the centre)
//	372-420	bottom bar: ON, REF, VBW, Averaging, MAX HOLD, CLEAR
//
// Scope settings are per receiver: the scope receiver byte is MAIN (0) / SUB
// (1), as are radio_state.rx[].scope and the scope rows. Averaging and MAX HOLD
// are done here (the rig has neither). A click in the spectrum or waterfall sets
// the receiver to that frequency on the tuning step, the wheel tunes it.
//

#include "ui/ui_scope.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL.h>
#include <lvgl.h>

#include "app/scale.h"
#include "ui/ui_theme.h"
#include "ui/ui_widgets.h"

#define C_PLOT_X	16
#define C_HEAD_H	28
#define C_EDGE_Y	28
#define C_SPEC_Y	44
#define C_SPEC_H	160
#define C_WF_Y		(C_SPEC_Y + C_SPEC_H)
#define C_WF_H		150
#define C_AXIS_Y	(C_WF_Y + C_WF_H)
#define C_BAR_Y		372
#define C_AXIS_N	5
#define C_GRID_X	10
#define C_GRID_Y	8

//
// Colours (0xAARRGGBB, the LVGL ARGB8888 pixel)
//

#define C_PX_BG		0xff000814u
#define C_PX_GRID	0xff1c2c44u
#define C_PX_GRID_MID	0xff34507au
#define C_PX_FILL	0xff2f6fd0u
#define C_PX_EDGE	0xffd8ecffu
#define C_PX_PEAK	0xffffa020u
#define C_PX_MAIN	0xffff3030u
#define C_PX_SUB	0xff30d040u

#define C_HEAD_BG	0x202020
#define C_MODE_ON	0xff8c1a
#define C_MODE_ON2	0xc85a00
#define C_RX_MAIN	0xd02020
#define C_RX_SUB	0x20a030

static const char *const C_MODE_NAMES[] = { "CENTER", "FIX", "SCROLL-C", "SCROLL-F" };
static const char *const C_SPEED_NAMES[] = { "FAST", "MID", "SLOW" };

struct scope_win {
	bool open;
	int ms;
	lv_display_t *disp;
	lv_indev_t *mouse;
	uint32_t win_id;

	//
	// Plot
	//
	lv_obj_t *spec;
	lv_obj_t *wf;
	uint32_t *spec_px;
	uint32_t *wf_px;
	uint8_t cur[UI_SCOPE_PLOT_W];
	uint8_t peak[UI_SCOPE_PLOT_W];
	float avg[UI_SCOPE_PLOT_W];
	bool have_row;
	bool avg_reset;
	uint32_t last_seq;
	uint64_t low_hz;
	uint64_t high_hz;
	uint64_t vfo_hz;
	bool out_of_range;	/* the last row: the edges are outside the band */
	int amp_max;

	//
	// Client-side display settings
	//
	int avg_n;		/* 1 off, 2-4 */
	bool max_hold;

	//
	// Rig scope settings as last shown
	//
	struct radio_scope_cfg cfg;
	bool scope_on;

	//
	// Header and bottom bar
	//
	lv_obj_t *hold;
	lv_obj_t *speed;
	lv_obj_t *span_dn;
	lv_obj_t *span_up;
	lv_obj_t *span;
	lv_obj_t *mode[4];
	lv_obj_t *edge_lo;
	lv_obj_t *edge_hi;
	lv_obj_t *grid;
	lv_obj_t *oor;
	lv_obj_t *axis[C_AXIS_N];
	lv_obj_t *on;
	lv_obj_t *ref;
	lv_obj_t *vbw;
	lv_obj_t *avg_btn;
	lv_obj_t *peak_btn;
};

static struct scope_win G_SCOPE[2];
static uint32_t G_PALETTE[256];

//
// Text and button helpers: set only on change, so nothing redraws needlessly
//

static void set_text(lv_obj_t *label, const char *text)
{
	if (strcmp(lv_label_get_text(label), text) != 0)
		lv_label_set_text(label, text);
}

static void set_button_text(lv_obj_t *btn, const char *text)
{
	set_text(lv_obj_get_child(btn, 0), text);
}

static void set_hidden(lv_obj_t *obj, bool hidden)
{
	if (hidden)
		lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
	else
		lv_obj_remove_flag(obj, LV_OBJ_FLAG_HIDDEN);
}

static void set_button_active(lv_obj_t *btn, bool on)
{
	lv_obj_set_style_bg_color(btn, lv_color_hex(on ? C_MODE_ON : UI_C_BTN_TOP), 0);
	lv_obj_set_style_bg_grad_color(btn, lv_color_hex(on ? C_MODE_ON2 : UI_C_BTN_BOTTOM), 0);
}

static lv_obj_t *small_button(lv_obj_t *parent, int32_t x, int32_t y, int32_t w, const char *text, bool led)
{
	lv_obj_t *b = ui_button(parent, x, y, w, 22, text, led);

	lv_obj_set_style_text_font(b, UI_F_TEXT, 0);
	return b;
}

//
// Waterfall colours: black, blue, cyan, yellow, red over 0-255
//

static void build_palette(void)
{
	static const uint32_t C_STOPS[] = { 0x000008, 0x0820a0, 0x10a0e0, 0xf0f020, 0xff2010, 0xffffff };
	const int n = (int)(sizeof(C_STOPS) / sizeof(C_STOPS[0])) - 1;

	for (int i = 0; i < 256; i++) {
		const int seg = i * n / 256;
		const int t = i * n % 256;
		const uint32_t a = C_STOPS[seg];
		const uint32_t b = C_STOPS[seg + 1];
		uint32_t px = 0xff000000u;

		for (int sh = 0; sh <= 16; sh += 8) {
			const int ca = (int)((a >> sh) & 0xffu);
			const int cb = (int)((b >> sh) & 0xffu);

			px |= (uint32_t)(ca + (cb - ca) * t / 256) << sh;
		}
		G_PALETTE[i] = px;
	}
}

//
// Drawing
//

static void draw_spectrum(struct scope_win *w)
{
	const int W = UI_SCOPE_PLOT_W;
	const int H = C_SPEC_H;
	const int amp = w->amp_max > 0 ? w->amp_max : 200;
	const int marker = w->have_row ? scale_scope_x(w->low_hz, w->high_hz, W, w->vfo_hz) : -1;
	const uint32_t marker_px = w->ms == 0 ? C_PX_MAIN : C_PX_SUB;

	for (int y = 0; y < H; y++) {
		uint32_t *row = w->spec_px + (size_t)y * (size_t)W;
		const bool hline = y % (H / C_GRID_Y) == 0;
		const uint32_t hpx = y == H / 2 ? C_PX_GRID_MID : C_PX_GRID;

		for (int x = 0; x < W; x++)
			row[x] = hline ? hpx : C_PX_BG;
		for (int g = 1; g < C_GRID_X; g++)
			row[g * W / C_GRID_X] = g == C_GRID_X / 2 ? C_PX_GRID_MID : C_PX_GRID;
	}
	if (!w->have_row) {
		lv_obj_invalidate(w->spec);
		return;
	}

	for (int x = 0; x < W; x++) {
		int v = (int)(w->avg[x] + 0.5f);
		int top;

		if (v > amp)
			v = amp;
		top = H - 1 - v * (H - 1) / amp;
		for (int y = top; y < H; y++)
			w->spec_px[(size_t)y * (size_t)W + (size_t)x] = y == top ? C_PX_EDGE : C_PX_FILL;
		if (w->max_hold) {
			const int p = w->peak[x] > amp ? amp : w->peak[x];
			const int py = H - 1 - p * (H - 1) / amp;

			w->spec_px[(size_t)py * (size_t)W + (size_t)x] = C_PX_PEAK;
		}
	}
	if (marker >= 0) {
		for (int y = 0; y < H; y++)
			w->spec_px[(size_t)y * (size_t)W + (size_t)marker] = marker_px;
	}
	lv_obj_invalidate(w->spec);
}

static void waterfall_push(struct scope_win *w)
{
	const int W = UI_SCOPE_PLOT_W;
	const int amp = w->amp_max > 0 ? w->amp_max : 200;

	memmove(w->wf_px + W, w->wf_px, (size_t)W * (size_t)(C_WF_H - 1) * sizeof(uint32_t));
	for (int x = 0; x < W; x++) {
		int v = (int)w->cur[x] * 255 / amp;

		w->wf_px[x] = G_PALETTE[v > 255 ? 255 : v];
	}
	lv_obj_invalidate(w->wf);
}

static void clear_plot(struct scope_win *w)
{
	const size_t n = (size_t)UI_SCOPE_PLOT_W * C_WF_H;

	w->have_row = false;
	w->avg_reset = true;
	w->last_seq = 0;
	memset(w->peak, 0, sizeof(w->peak));
	for (size_t i = 0; i < n; i++)
		w->wf_px[i] = G_PALETTE[0];
	lv_obj_invalidate(w->wf);
	draw_spectrum(w);
}

//
// One new row: resampled to the plot width, averaged, peaks kept
//

static void take_row(struct scope_win *w, const struct radio_scope_row *row)
{
	const int W = UI_SCOPE_PLOT_W;

	if (row->len == 0)
		return;
	if (row->low_hz != w->low_hz || row->high_hz != w->high_hz) {
		w->avg_reset = true;	/* new span or edges: old averages and peaks are elsewhere */
		memset(w->peak, 0, sizeof(w->peak));
	}
	for (int x = 0; x < W; x++)
		w->cur[x] = row->bins[(size_t)x * row->len / (size_t)W];
	scale_average(w->avg, w->cur, (size_t)W, w->avg_n, w->avg_reset);
	w->avg_reset = false;
	for (int x = 0; x < W; x++) {
		if (w->cur[x] > w->peak[x])
			w->peak[x] = w->cur[x];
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
		snprintf(out, size, "%s%lld", s, (long long)(a / 1000));
	else
		snprintf(out, size, "%s%lld.%lld", s, (long long)(a / 1000), (long long)((a % 1000) / 100));
}

static void update_labels(struct scope_win *w)
{
	char t[48];
	char k[24];

	if (!w->have_row) {
		set_text(w->edge_lo, "---");
		set_text(w->edge_hi, "---");
		set_text(w->grid, "");
		for (int i = 0; i < C_AXIS_N; i++)
			set_text(w->axis[i], "");
		return;
	}
	scale_edge_text(w->low_hz, t, sizeof(t));
	set_text(w->edge_lo, t);
	scale_edge_text(w->high_hz, t, sizeof(t));
	set_text(w->edge_hi, t);
	khz_text((int64_t)((w->high_hz - w->low_hz) / C_GRID_X), false, k, sizeof(k));
	snprintf(t, sizeof(t), "Grid %sk / 10dB", k);
	set_text(w->grid, t);
	for (int i = 0; i < C_AXIS_N; i++) {
		const int64_t span = (int64_t)(w->high_hz - w->low_hz);

		khz_text(span * i / (C_AXIS_N - 1) - span / 2, true, k, sizeof(k));
		set_text(w->axis[i], k);
	}
}

static void update_controls(struct scope_win *w, const struct radio_state *st, bool connected)
{
	const struct radio_scope_cfg *c = &st->rx[w->ms].scope;
	char t[48];

	for (int i = 0; i < 4; i++)
		set_button_active(w->mode[i], connected && c->mode.valid && c->mode.value == i);
	ui_button_set_led(w->hold, connected && c->hold.valid && c->hold.value != 0);
	set_button_text(w->speed, connected && c->speed.valid && c->speed.value >= 0 && c->speed.value <= 2 ?
		C_SPEED_NAMES[c->speed.value] : "SPEED");
	if (connected && c->span_hz.valid) {
		scale_span_text((uint32_t)c->span_hz.value, t, sizeof(t));
		set_text(w->span, t);
	} else {
		set_text(w->span, "");
	}
	ui_button_set_led(w->on, connected && st->scope_on.valid && st->scope_on.value != 0);
	if (connected && c->ref.valid) {
		const int r = c->ref.value;

		snprintf(t, sizeof(t), "REF Level: %s%d.%d dB", r < 0 ? "-" : (r > 0 ? "+" : ""), abs(r) / 10, abs(r) % 10);
	} else {
		snprintf(t, sizeof(t), "REF Level: ---");
	}
	set_text(w->ref, t);
	set_button_text(w->vbw, connected && c->vbw.valid ? (c->vbw.value != 0 ? "VBW: WIDE" : "VBW: NAR") : "VBW: ---");
	if (w->avg_n <= 1)
		snprintf(t, sizeof(t), "Averaging: OFF");
	else
		snprintf(t, sizeof(t), "Averaging: %d", w->avg_n);
	set_button_text(w->avg_btn, t);
	ui_button_set_led(w->peak_btn, w->max_hold);
}

//
// Controls: user data is the window
//

static struct scope_win *win_of(lv_event_t *e)
{
	return lv_event_get_user_data(e);
}

static const struct radio_scope_cfg *cfg_of(const struct scope_win *w)
{
	return &w->cfg;
}

static void on_hold(lv_event_t *e)
{
	struct scope_win *w = win_of(e);
	const struct radio_value *h = &cfg_of(w)->hold;

	link_scope_set(w->ms, "Scope Hold", h->valid && h->value != 0 ? 0 : 1);
}

static void on_speed(lv_event_t *e)
{
	struct scope_win *w = win_of(e);
	const struct radio_value *s = &cfg_of(w)->speed;

	link_scope_set(w->ms, "Scope Speed", s->valid ? (s->value + 1) % 3 : 1);
}

static void on_span_dn(lv_event_t *e)
{
	link_scope_span(win_of(e)->ms, -1);
}

static void on_span_up(lv_event_t *e)
{
	link_scope_span(win_of(e)->ms, 1);
}

static void on_mode(lv_event_t *e)
{
	struct scope_win *w = win_of(e);
	lv_obj_t *btn = lv_event_get_target(e);

	for (int i = 0; i < 4; i++) {
		if (w->mode[i] == btn)
			link_scope_set(w->ms, "Scope Mode", i);
	}
}

static void on_on(lv_event_t *e)
{
	struct scope_win *w = win_of(e);

	link_scope_set(0, "Scope On/Off", w->scope_on ? 0 : 1);
}

static void ref_step(struct scope_win *w, int tenths)
{
	const struct radio_value *r = &cfg_of(w)->ref;
	int v = (r->valid ? r->value : 0) + tenths;

	if (v < -300)
		v = -300;
	if (v > 300)
		v = 300;
	link_scope_set(w->ms, "Scope Ref", v);
}

static void on_ref_dn(lv_event_t *e)
{
	ref_step(win_of(e), -5);
}

static void on_ref_up(lv_event_t *e)
{
	ref_step(win_of(e), 5);
}

static void on_vbw(lv_event_t *e)
{
	struct scope_win *w = win_of(e);
	const struct radio_value *v = &cfg_of(w)->vbw;

	link_scope_set(w->ms, "Scope VBW", v->valid && v->value != 0 ? 0 : 1);
}

static void on_avg(lv_event_t *e)
{
	struct scope_win *w = win_of(e);

	w->avg_n = w->avg_n >= 4 ? 1 : w->avg_n + 1;
	w->avg_reset = true;
}

static void on_peak(lv_event_t *e)
{
	struct scope_win *w = win_of(e);

	w->max_hold = !w->max_hold;
	memset(w->peak, 0, sizeof(w->peak));
	draw_spectrum(w);
}

static void on_clear(lv_event_t *e)
{
	struct scope_win *w = win_of(e);

	memset(w->peak, 0, sizeof(w->peak));
	draw_spectrum(w);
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
	hz = scale_scope_freq(w->low_hz, w->high_hz, UI_SCOPE_PLOT_W, p.x - a.x1);
	link_set_freq(w->ms, scale_round_step(hz, link_get_step()));
}

//
// Building one window
//

static lv_obj_t *canvas(lv_obj_t *scr, struct scope_win *w, int32_t y, int32_t h, uint32_t *px)
{
	lv_obj_t *c = lv_canvas_create(scr);

	lv_canvas_set_buffer(c, px, UI_SCOPE_PLOT_W, h, LV_COLOR_FORMAT_ARGB8888);
	lv_obj_set_pos(c, C_PLOT_X, y);
	lv_obj_add_flag(c, LV_OBJ_FLAG_CLICKABLE);
	lv_obj_add_event_cb(c, on_plot_press, LV_EVENT_PRESSED, w);
	return c;
}

static void build_header(lv_obj_t *scr, struct scope_win *w)
{
	static const int32_t C_MODE_X[] = { 414, 474, 510, 586 };
	static const int32_t C_MODE_W[] = { 58, 34, 74, 74 };
	lv_obj_t *head = ui_box(scr, 0, 0, UI_SCOPE_W, C_HEAD_H, C_HEAD_BG);
	lv_obj_t *rx;

	w->hold = small_button(head, 4, 3, 56, "HOLD", true);
	ui_button_on_click(w->hold, on_hold, w);
	w->speed = small_button(head, 62, 3, 48, "SPEED", false);
	ui_button_on_click(w->speed, on_speed, w);
	w->span_dn = small_button(head, 116, 3, 22, LV_SYMBOL_LEFT, false);
	ui_button_on_click(w->span_dn, on_span_dn, w);
	w->span = ui_text(head, 138, 6, "", UI_F_TEXT, UI_C_LCD_TEXT);
	lv_obj_set_width(w->span, 56);
	lv_obj_set_style_text_align(w->span, LV_TEXT_ALIGN_CENTER, 0);
	w->span_up = small_button(head, 196, 3, 22, LV_SYMBOL_RIGHT, false);
	ui_button_on_click(w->span_up, on_span_up, w);

	ui_text(head, 256, 6, "SPECTRUM SCOPE", UI_F_BUTTON, UI_C_PANEL_TITLE);

	for (int i = 0; i < 4; i++) {
		w->mode[i] = small_button(head, C_MODE_X[i], 3, C_MODE_W[i], C_MODE_NAMES[i], false);
		ui_button_on_click(w->mode[i], on_mode, w);
	}

	rx = ui_box(head, 666, 3, 50, 22, w->ms == 0 ? C_RX_MAIN : C_RX_SUB);
	lv_obj_set_style_radius(rx, 2, 0);
	lv_obj_center(ui_text(rx, 0, 0, w->ms == 0 ? "MAIN" : "SUB", UI_F_TEXT, 0xffffff));
}

static void build_edges_axis(lv_obj_t *scr, struct scope_win *w)
{
	w->edge_lo = ui_text(scr, C_PLOT_X, C_EDGE_Y + 1, "---", UI_F_TEXT, UI_C_LCD_TEXT);
	w->grid = ui_text(scr, C_PLOT_X + UI_SCOPE_PLOT_W / 2 - 60, C_EDGE_Y + 1, "", UI_F_TEXT, UI_C_LCD_SCALE);
	lv_obj_set_width(w->grid, 120);
	lv_obj_set_style_text_align(w->grid, LV_TEXT_ALIGN_CENTER, 0);
	w->edge_hi = ui_text(scr, C_PLOT_X + UI_SCOPE_PLOT_W - 100, C_EDGE_Y + 1, "---", UI_F_TEXT, UI_C_LCD_TEXT);
	lv_obj_set_width(w->edge_hi, 100);
	lv_obj_set_style_text_align(w->edge_hi, LV_TEXT_ALIGN_RIGHT, 0);

	w->oor = ui_text(scr, C_PLOT_X + 8, C_SPEC_Y + 6, "OUT OF RANGE", UI_F_BUTTON, UI_C_LCD_SCALE_HOT);
	lv_obj_add_flag(w->oor, LV_OBJ_FLAG_HIDDEN);

	for (int i = 0; i < C_AXIS_N; i++) {
		const int32_t x = C_PLOT_X + i * (UI_SCOPE_PLOT_W - 1) / (C_AXIS_N - 1);

		w->axis[i] = ui_text(scr, x - 30, C_AXIS_Y + 1, "", UI_F_SMALL, UI_C_LCD_SCALE);
		lv_obj_set_width(w->axis[i], 60);
		lv_obj_set_style_text_align(w->axis[i], i == 0 ? LV_TEXT_ALIGN_RIGHT :
			(i == C_AXIS_N - 1 ? LV_TEXT_ALIGN_LEFT : LV_TEXT_ALIGN_CENTER), 0);
		if (i == 0)
			lv_obj_set_x(w->axis[i], x - 60 + 14);
		if (i == C_AXIS_N - 1)
			lv_obj_set_x(w->axis[i], x - 14);
	}
}

static void build_bar(lv_obj_t *scr, struct scope_win *w)
{
	lv_obj_t *bar = ui_box(scr, 0, C_BAR_Y, UI_SCOPE_W, UI_SCOPE_H - C_BAR_Y, C_HEAD_BG);
	lv_obj_t *b;

	w->on = ui_button(bar, 8, 10, 54, 28, "ON", true);
	ui_button_on_click(w->on, on_on, w);

	b = ui_button(bar, 76, 10, 28, 28, LV_SYMBOL_MINUS, false);
	ui_button_on_click(b, on_ref_dn, w);
	w->ref = ui_text(bar, 108, 16, "REF Level: ---", UI_F_TEXT, UI_C_LCD_TEXT);
	lv_obj_set_width(w->ref, 132);
	b = ui_button(bar, 242, 10, 28, 28, LV_SYMBOL_PLUS, false);
	ui_button_on_click(b, on_ref_up, w);

	w->vbw = ui_button(bar, 284, 10, 96, 28, "VBW: ---", false);
	lv_obj_set_style_text_font(w->vbw, UI_F_TEXT, 0);
	ui_button_on_click(w->vbw, on_vbw, w);
	w->avg_btn = ui_button(bar, 386, 10, 116, 28, "Averaging: OFF", false);
	lv_obj_set_style_text_font(w->avg_btn, UI_F_TEXT, 0);
	ui_button_on_click(w->avg_btn, on_avg, w);
	w->peak_btn = ui_button(bar, 516, 10, 100, 28, "MAX HOLD", true);
	lv_obj_set_style_text_font(w->peak_btn, UI_F_TEXT, 0);
	ui_button_on_click(w->peak_btn, on_peak, w);
	b = ui_button(bar, 620, 10, 92, 28, "CLEAR", false);
	lv_obj_set_style_text_font(b, UI_F_TEXT, 0);
	ui_button_on_click(b, on_clear, w);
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
	if (G_PALETTE[0] == 0)
		build_palette();

	memset(w, 0, sizeof(*w));
	w->ms = main_sub;
	w->avg_n = 1;
	w->spec_px = malloc((size_t)UI_SCOPE_PLOT_W * C_SPEC_H * sizeof(uint32_t));
	w->wf_px = malloc((size_t)UI_SCOPE_PLOT_W * C_WF_H * sizeof(uint32_t));
	w->disp = w->spec_px != NULL && w->wf_px != NULL ? lv_sdl_window_create(UI_SCOPE_W, UI_SCOPE_H) : NULL;
	if (w->disp == NULL) {
		free(w->spec_px);
		free(w->wf_px);
		memset(w, 0, sizeof(*w));
		return false;
	}
	lv_sdl_window_set_title(w->disp, main_sub == 0 ? "Spectrum Scope (MAIN)" : "Spectrum Scope (SUB)");
	sw = SDL_RenderGetWindow(lv_sdl_window_get_renderer(w->disp));
	w->win_id = sw != NULL ? SDL_GetWindowID(sw) : 0;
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

	scr = lv_display_get_screen_active(w->disp);
	lv_obj_set_style_bg_color(scr, lv_color_hex(UI_C_LCD_BG), 0);
	lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
	lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);

	build_header(scr, w);
	build_edges_axis(scr, w);
	w->spec = canvas(scr, w, C_SPEC_Y, C_SPEC_H, w->spec_px);
	w->wf = canvas(scr, w, C_WF_Y, C_WF_H, w->wf_px);
	build_bar(scr, w);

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

static void update_one(struct scope_win *w, const struct link_view *v)
{
	const struct radio_state *st = &v->radio;
	struct radio_scope_row row;
	bool drawn = false;

	if (!v->connected) {
		if (w->have_row)
			clear_plot(w);
		memset(&w->cfg, 0, sizeof(w->cfg));
		w->scope_on = false;
		update_controls(w, st, false);
		update_labels(w);
		return;
	}

	w->cfg = st->rx[w->ms].scope;
	w->scope_on = st->scope_on.valid && st->scope_on.value != 0;
	w->amp_max = st->amp_max;
	if (st->receivers >= 2 || w->ms == 0) {
		const struct radio_rx *rx = &st->rx[link_rx_index(st, w->ms)];

		if (rx->freq_valid[0] && rx->freq_hz[0] != w->vfo_hz) {
			w->vfo_hz = rx->freq_hz[0];
			drawn = true;
		}
	}
	if (link_scope_row(w->ms, &row) && row.valid && row.seq != w->last_seq) {
		w->last_seq = row.seq;
		w->out_of_range = row.oor;
		take_row(w, &row);
		drawn = true;
	}
	update_controls(w, st, true);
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

bool ui_scope_wheel(int main_sub, int32_t x, int32_t y, int dy)
{
	if (!ui_scope_is_open(main_sub))
		return false;
	if (x < C_PLOT_X || x >= C_PLOT_X + UI_SCOPE_PLOT_W || y < C_SPEC_Y || y >= C_WF_Y + C_WF_H)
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
