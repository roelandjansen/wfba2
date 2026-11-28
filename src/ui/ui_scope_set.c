// SPDX-License-Identifier: GPL-3.0-or-later
//
// The scope SET dialog.
//
// One dialog per scope window, built on that window's screen when SET is first
// pressed and hidden / shown after. The General tab's dropdowns show the settings
// (and the rig's scope during TX and CENTER type) on every update; a change goes to
// the settings (saved, the scopes redrawn) or the rig. The Fixed Edges tab lists
// each edge range with its four edges as read from the rig (read a few a poll when
// the tab opens, or with READ); a row picks an edge, its low and high are typed in
// MHz and SET sends them (the rig reads the edge back).
//

#include "ui/ui_scope_set.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "app/scale.h"
#include "ui/ui_scope.h"
#include "ui/ui_theme.h"
#include "ui/ui_widgets.h"

#define C_X		10
#define C_Y		26
#define C_W		700
#define C_H		340
#define C_ROW_H		24
#define C_EDGE_READS	8		/* edge reads a poll */
#define C_EDGE_ROWS	(4 * 16 + 1)

enum setting {
	S_DURING_TX,
	S_MAX_HOLD,
	S_CENTER_TYPE,
	S_MARKER,
	S_WAVEFORM,
	S_WF_SPEED,
	S_WF_PEAK,
	S_WF_AUTOHIDE,
	S_COUNT
};

enum colour {
	COL_FILL,
	COL_LINE,
	COL_PEAK,
	COL_COUNT
};

struct dialog {
	lv_obj_t *panel;
	lv_obj_t *tab_btn[2];
	lv_obj_t *page[2];
	lv_obj_t *drop[S_COUNT];
	lv_obj_t *swatch[COL_COUNT];

	//
	// Fixed Edges
	//
	lv_obj_t *table;
	lv_obj_t *low;
	lv_obj_t *high;
	lv_obj_t *note;
	int pick_range;
	int pick_edge;
	int read_next;			/* edge reads to go: range * 4 + edge index, -1 none */
	uint32_t seq_shown;
	int ranges_shown;
};

static struct dialog G_D[2];
static struct prefs_scope *G_S;
static void (*G_CHANGED)(void);

static const unsigned int C_SWATCHES[] = {
	0xff4a7c, 0xffff80, 0x00807c, 0xffffff, 0x00e0ff, 0x40e040, 0xff9020, 0x4080ff, 0xff3030, 0xa0a0a0
};

void ui_scope_set_init(struct prefs_scope *s, void (*changed)(void))
{
	G_S = s;
	G_CHANGED = changed;
}

static void saved(void)
{
	if (G_CHANGED != NULL)
		G_CHANGED();
	ui_scope_redraw();
}

static int ms_of(lv_event_t *e)
{
	return (int)(intptr_t)lv_event_get_user_data(e);
}

//
// General
//

static void swatch_show(struct dialog *d)
{
	const unsigned int c[COL_COUNT] = { G_S->color_fill, G_S->color_line, G_S->color_peak };

	for (int i = 0; i < COL_COUNT; i++)
		lv_obj_set_style_bg_color(d->swatch[i], lv_color_hex(c[i]), 0);
}

static void on_drop(lv_event_t *e)
{
	const int ms = ms_of(e);
	lv_obj_t *dd = lv_event_get_target(e);
	const int v = (int)lv_dropdown_get_selected(dd);
	struct dialog *d = &G_D[ms];

	if (dd == d->drop[S_DURING_TX]) {
		link_scope_set(0, "Scope During TX", v);
		return;
	}
	if (dd == d->drop[S_CENTER_TYPE]) {
		link_scope_set(ms, "Scope Center Type", v);
		return;
	}
	if (dd == d->drop[S_MAX_HOLD])
		G_S->max_hold = (enum prefs_max_hold)v;
	else if (dd == d->drop[S_MARKER])
		G_S->marker = (enum prefs_marker)v;
	else if (dd == d->drop[S_WAVEFORM])
		G_S->waveform = (enum prefs_waveform)v;
	else if (dd == d->drop[S_WF_SPEED])
		G_S->wf_speed = (enum prefs_speed)v;
	else if (dd == d->drop[S_WF_PEAK])
		G_S->wf_peak_grid = v + 1;
	else if (dd == d->drop[S_WF_AUTOHIDE])
		G_S->wf_marker_autohide = v != 0;
	saved();
}

// A click on a colour: the next of the swatches
static void on_swatch(lv_event_t *e)
{
	const int ms = ms_of(e);
	struct dialog *d = &G_D[ms];
	lv_obj_t *t = lv_event_get_target(e);
	unsigned int *c = t == d->swatch[COL_FILL] ? &G_S->color_fill :
		(t == d->swatch[COL_LINE] ? &G_S->color_line : &G_S->color_peak);
	const size_t n = sizeof(C_SWATCHES) / sizeof(C_SWATCHES[0]);
	size_t i = 0;

	while (i < n && C_SWATCHES[i] != *c)
		i++;
	*c = C_SWATCHES[i < n ? (i + 1) % n : 0];
	swatch_show(d);
	saved();
}

static void on_default_colours(lv_event_t *e)
{
	G_S->color_fill = PREFS_COLOR_FILL;
	G_S->color_line = PREFS_COLOR_LINE;
	G_S->color_peak = PREFS_COLOR_PEAK;
	swatch_show(&G_D[ms_of(e)]);
	saved();
}

static lv_obj_t *row_label(lv_obj_t *page, int row, const char *text)
{
	return ui_text(page, 16, 8 + row * C_ROW_H + 4, text, UI_F_TEXT, UI_C_PANEL_TITLE);
}

static lv_obj_t *dropdown(lv_obj_t *page, int ms, int row, const char *options)
{
	lv_obj_t *dd = lv_dropdown_create(page);

	lv_obj_set_pos(dd, 330, 8 + row * C_ROW_H);
	lv_obj_set_size(dd, 260, 22);
	lv_dropdown_set_options(dd, options);
	lv_obj_set_style_text_font(dd, UI_F_TEXT, 0);
	lv_obj_set_style_pad_ver(dd, 3, 0);
	lv_obj_set_style_text_font(lv_dropdown_get_list(dd), UI_F_TEXT, 0);
	lv_obj_add_event_cb(dd, on_drop, LV_EVENT_VALUE_CHANGED, (void *)(intptr_t)ms);
	return dd;
}

static void build_general(lv_obj_t *page, struct dialog *d, int ms)
{
	static const char *const C_COLOURS[] = {
		"Waveform Color (Current)", "Waveform Color (Line)", "Waveform Color (Max Hold)"
	};
	lv_obj_t *b;

	row_label(page, 0, "Scope during TX (CENTER Type)");
	d->drop[S_DURING_TX] = dropdown(page, ms, 0, "OFF\nON");
	row_label(page, 1, "Max Hold");
	d->drop[S_MAX_HOLD] = dropdown(page, ms, 1, "OFF\n10s Hold\nON");
	row_label(page, 2, "CENTER Type Display");
	d->drop[S_CENTER_TYPE] = dropdown(page, ms, 2,
		"Filter Center\nCarrier Point Center\nCarrier Point Center (Abs. Freq.)");
	row_label(page, 3, "Marker Position (FIX Type/SCROLL Type)");
	d->drop[S_MARKER] = dropdown(page, ms, 3, "Filter Center\nCarrier Point");
	row_label(page, 4, "Waveform Type");
	d->drop[S_WAVEFORM] = dropdown(page, ms, 4, "Fill\nLine\nFill+Line");
	for (int i = 0; i < COL_COUNT; i++) {
		row_label(page, 5 + i, C_COLOURS[i]);
		d->swatch[i] = ui_box(page, 330, 8 + (5 + i) * C_ROW_H, 60, 20, 0x000000);
		lv_obj_set_style_border_width(d->swatch[i], 1, 0);
		lv_obj_set_style_border_color(d->swatch[i], lv_color_hex(0x808080), 0);
		lv_obj_add_flag(d->swatch[i], LV_OBJ_FLAG_CLICKABLE);
		lv_obj_add_event_cb(d->swatch[i], on_swatch, LV_EVENT_CLICKED, (void *)(intptr_t)ms);
	}
	b = ui_button(page, 420, 8 + 6 * C_ROW_H - 2, 130, 24, "Default Colors", false);
	lv_obj_set_style_text_font(b, UI_F_TEXT, 0);
	ui_button_on_click(b, on_default_colours, (void *)(intptr_t)ms);
	row_label(page, 8, "Waterfall Speed");
	d->drop[S_WF_SPEED] = dropdown(page, ms, 8, "Slow\nMid\nFast");
	row_label(page, 9, "Waterfall Peak Color Level");
	d->drop[S_WF_PEAK] = dropdown(page, ms, 9,
		"Grid 1\nGrid 2\nGrid 3\nGrid 4\nGrid 5\nGrid 6\nGrid 7\nGrid 8\nGrid 9\nGrid 10");
	row_label(page, 10, "Waterfall Marker Auto-hide");
	d->drop[S_WF_AUTOHIDE] = dropdown(page, ms, 10, "OFF\nON");
	swatch_show(d);
}

static void drop_show(lv_obj_t *dd, int v, bool known)
{
	lv_obj_set_state(dd, LV_STATE_DISABLED, !known);
	if (known && (int)lv_dropdown_get_selected(dd) != v && !lv_dropdown_is_open(dd))
		lv_dropdown_set_selected(dd, (uint32_t)v);
}

static void update_general(struct dialog *d, int ms, const struct link_view *v)
{
	static const struct radio_value C_NONE;
	const bool on = v != NULL && v->connected;
	const struct radio_value *tx = on ? &v->radio.scope_during_tx : &C_NONE;
	const struct radio_value *ct = on ? &v->radio.rx[ms].scope.center_type : &C_NONE;

	drop_show(d->drop[S_DURING_TX], on && tx->valid ? tx->value : 0, on && tx->valid);
	drop_show(d->drop[S_CENTER_TYPE], on && ct->valid ? ct->value : 0, on && ct->valid);
	drop_show(d->drop[S_MAX_HOLD], (int)G_S->max_hold, true);
	drop_show(d->drop[S_MARKER], (int)G_S->marker, true);
	drop_show(d->drop[S_WAVEFORM], (int)G_S->waveform, true);
	drop_show(d->drop[S_WF_SPEED], (int)G_S->wf_speed, true);
	drop_show(d->drop[S_WF_PEAK], G_S->wf_peak_grid - 1, true);
	drop_show(d->drop[S_WF_AUTOHIDE], G_S->wf_marker_autohide ? 1 : 0, true);
}

//
// Fixed Edges
//

static void mhz_text(uint64_t hz, char *out, size_t size)
{
	snprintf(out, size, "%llu.%03llu", (unsigned long long)(hz / 1000000u),
		(unsigned long long)((hz / 1000u) % 1000u));
}

static void on_edge_pick(lv_event_t *e)
{
	struct dialog *d = &G_D[ms_of(e)];
	struct radio_scope_edge edge;
	uint32_t row;
	uint32_t col;
	char t[24];

	lv_table_get_selected_cell(d->table, &row, &col);
	if (row == LV_TABLE_CELL_NONE || row == 0)
		return;
	d->pick_range = (int)(row - 1) / 4 + 1;
	d->pick_edge = (int)(row - 1) % 4 + 1;
	if (link_fixed_edge_get(d->pick_range, d->pick_edge, &edge)) {
		mhz_text(edge.low_hz, t, sizeof(t));
		lv_textarea_set_text(d->low, t);
		mhz_text(edge.high_hz, t, sizeof(t));
		lv_textarea_set_text(d->high, t);
	}
	snprintf(t, sizeof(t), "Edge %d.%d", d->pick_range, d->pick_edge);
	lv_label_set_text(d->note, t);
}

static void on_edge_set(lv_event_t *e)
{
	struct dialog *d = &G_D[ms_of(e)];
	uint64_t low;
	uint64_t high;

	if (d->pick_range < 1) {
		lv_label_set_text(d->note, "Pick an edge first");
		return;
	}
	if (!scale_parse_mhz(lv_textarea_get_text(d->low), &low) || !scale_parse_mhz(lv_textarea_get_text(d->high), &high) ||
			link_fixed_edge_set(d->pick_range, d->pick_edge, low, high) != 0) {
		lv_label_set_text(d->note, "Not set: low and high in MHz, inside the band");
		return;
	}
	lv_label_set_text(d->note, "Set");
}

static void on_edge_read(lv_event_t *e)
{
	G_D[ms_of(e)].read_next = 0;
}

static void build_edges(lv_obj_t *page, struct dialog *d, int ms)
{
	lv_obj_t *t = lv_table_create(page);
	lv_obj_t *b;

	lv_obj_set_pos(t, 6, 4);
	lv_obj_set_size(t, 430, 266);
	lv_table_set_column_count(t, 3);
	lv_table_set_column_width(t, 0, 140);
	lv_table_set_column_width(t, 1, 60);
	lv_table_set_column_width(t, 2, 200);
	lv_obj_set_style_text_font(t, UI_F_TEXT, LV_PART_ITEMS);
	lv_obj_set_style_pad_ver(t, 2, LV_PART_ITEMS);
	lv_table_set_cell_value(t, 0, 0, "Band");
	lv_table_set_cell_value(t, 0, 1, "Edge");
	lv_table_set_cell_value(t, 0, 2, "Freq Low  -  Freq High");
	lv_obj_add_event_cb(t, on_edge_pick, LV_EVENT_VALUE_CHANGED, (void *)(intptr_t)ms);
	d->table = t;

	ui_text(page, 452, 10, "Freq Low (MHz)", UI_F_TEXT, UI_C_PANEL_TITLE);
	d->low = lv_textarea_create(page);
	ui_text(page, 452, 70, "Freq High (MHz)", UI_F_TEXT, UI_C_PANEL_TITLE);
	d->high = lv_textarea_create(page);
	for (int i = 0; i < 2; i++) {
		lv_obj_t *ta = i == 0 ? d->low : d->high;

		lv_obj_set_pos(ta, 452, 30 + i * 60);
		lv_obj_set_size(ta, 160, 30);
		lv_textarea_set_one_line(ta, true);
		lv_textarea_set_accepted_chars(ta, "0123456789.");
		lv_textarea_set_max_length(ta, 12);
		lv_obj_set_style_text_font(ta, UI_F_TEXT, 0);
		lv_group_add_obj(ui_scope_group(ms), ta);
	}
	b = ui_button(page, 452, 140, 76, 26, "SET", false);
	lv_obj_set_style_text_font(b, UI_F_TEXT, 0);
	ui_button_on_click(b, on_edge_set, (void *)(intptr_t)ms);
	b = ui_button(page, 536, 140, 76, 26, "READ", false);
	lv_obj_set_style_text_font(b, UI_F_TEXT, 0);
	ui_button_on_click(b, on_edge_read, (void *)(intptr_t)ms);
	d->note = ui_text(page, 452, 180, "Pick an edge", UI_F_TEXT, UI_C_PANEL_TITLE);
	lv_obj_set_width(d->note, 230);
	lv_label_set_long_mode(d->note, LV_LABEL_LONG_WRAP);
}

static void update_edges(struct dialog *d, const struct link_view *v)
{
	const int ranges = v != NULL && v->connected ? link_edge_ranges() : 0;
	const uint32_t seq = ranges > 0 ? link_fixed_edge_seq() : 0;

	// The reads still to go, a few a poll
	for (int i = 0; i < C_EDGE_READS && d->read_next >= 0 && d->read_next < ranges * 4; i++) {
		if (link_fixed_edge_read(d->read_next / 4 + 1, d->read_next % 4 + 1) != 0)
			break;
		d->read_next++;
	}
	if (d->read_next >= ranges * 4)
		d->read_next = -1;

	if (ranges == d->ranges_shown && seq == d->seq_shown)
		return;
	d->ranges_shown = ranges;
	d->seq_shown = seq;
	lv_table_set_row_count(d->table, (uint32_t)(ranges > 16 ? 16 : ranges) * 4 + 1);
	for (int r = 1; r <= ranges && r <= 16; r++) {
		uint64_t lo;
		uint64_t hi;
		char t[48];

		for (int e = 1; e <= 4; e++) {
			const uint32_t row = (uint32_t)((r - 1) * 4 + e);
			struct radio_scope_edge edge;

			if (e == 1 && link_edge_range_hz(r, &lo, &hi)) {
				snprintf(t, sizeof(t), "%llu.%02llu - %llu.%02llu", (unsigned long long)(lo / 1000000u),
					(unsigned long long)((lo / 10000u) % 100u), (unsigned long long)(hi / 1000000u),
					(unsigned long long)((hi / 10000u) % 100u));
				lv_table_set_cell_value(d->table, row, 0, t);
			} else {
				lv_table_set_cell_value(d->table, row, 0, "");
			}
			snprintf(t, sizeof(t), "%d", e);
			lv_table_set_cell_value(d->table, row, 1, t);
			if (link_fixed_edge_get(r, e, &edge)) {
				char a[24];
				char b[24];

				mhz_text(edge.low_hz, a, sizeof(a));
				mhz_text(edge.high_hz, b, sizeof(b));
				snprintf(t, sizeof(t), "%.20s  -  %.20s", a, b);
			} else {
				snprintf(t, sizeof(t), "---");
			}
			lv_table_set_cell_value(d->table, row, 2, t);
		}
	}
}

//
// The dialog
//

static void show_tab(struct dialog *d, int tab)
{
	for (int i = 0; i < 2; i++) {
		if (i == tab)
			lv_obj_remove_flag(d->page[i], LV_OBJ_FLAG_HIDDEN);
		else
			lv_obj_add_flag(d->page[i], LV_OBJ_FLAG_HIDDEN);
		lv_obj_set_style_bg_color(d->tab_btn[i], lv_color_hex(i == tab ? 0x1f6fc0 : UI_C_BTN_TOP), 0);
		lv_obj_set_style_bg_grad_color(d->tab_btn[i], lv_color_hex(i == tab ? 0x0c3a78 : UI_C_BTN_BOTTOM), 0);
		lv_obj_set_style_text_color(d->tab_btn[i], lv_color_hex(i == tab ? 0xffffff : UI_C_BTN_TEXT), 0);
		lv_obj_set_style_bg_grad_stop(d->tab_btn[i], i == tab ? 255 : UI_C_BTN_GRAD_STOP, 0);
	}
}

static void on_tab(lv_event_t *e)
{
	struct dialog *d = &G_D[ms_of(e)];
	const int tab = lv_event_get_target(e) == d->tab_btn[1] ? 1 : 0;

	show_tab(d, tab);
	if (tab == 1 && d->seq_shown == 0)
		d->read_next = 0;	/* the first time: read the rig's edges */
}

static void on_close(lv_event_t *e)
{
	lv_obj_add_flag(G_D[ms_of(e)].panel, LV_OBJ_FLAG_HIDDEN);
}

static void build(int ms)
{
	struct dialog *d = &G_D[ms];
	lv_obj_t *scr = ui_scope_screen(ms);
	lv_obj_t *p;
	lv_obj_t *b;

	memset(d, 0, sizeof(*d));
	d->read_next = -1;
	d->ranges_shown = -1;
	p = ui_panel(scr, C_X, C_Y, C_W, C_H, NULL);
	d->panel = p;
	ui_text(p, 12, 6, "Spectrum Scope Setting", UI_F_BUTTON, UI_C_PANEL_TITLE);
	for (int i = 0; i < 2; i++) {
		d->tab_btn[i] = ui_button(p, 230 + i * 110, 4, 100, 22, i == 0 ? "General" : "Fixed Edges", false);
		lv_obj_set_style_text_font(d->tab_btn[i], UI_F_TEXT, 0);
		ui_button_on_click(d->tab_btn[i], on_tab, (void *)(intptr_t)ms);
		d->page[i] = ui_box(p, 4, 30, C_W - 8, C_H - 36, UI_C_PANEL_BG);
		lv_obj_add_flag(d->page[i], LV_OBJ_FLAG_SCROLLABLE);
	}
	b = ui_button(p, C_W - 92, 4, 80, 22, "CLOSE", false);
	lv_obj_set_style_text_font(b, UI_F_TEXT, 0);
	ui_button_on_click(b, on_close, (void *)(intptr_t)ms);
	build_general(d->page[0], d, ms);
	build_edges(d->page[1], d, ms);
	show_tab(d, 0);
}

void ui_scope_set_toggle(int ms)
{
	struct dialog *d;

	if (ms < 0 || ms > 1 || G_S == NULL || ui_scope_screen(ms) == NULL)
		return;
	d = &G_D[ms];
	if (d->panel == NULL) {
		build(ms);
		return;
	}
	if (lv_obj_has_flag(d->panel, LV_OBJ_FLAG_HIDDEN)) {
		lv_obj_remove_flag(d->panel, LV_OBJ_FLAG_HIDDEN);
		lv_obj_move_foreground(d->panel);
	} else {
		lv_obj_add_flag(d->panel, LV_OBJ_FLAG_HIDDEN);
	}
}

void ui_scope_set_forget(int ms)
{
	if (ms >= 0 && ms <= 1)
		memset(&G_D[ms], 0, sizeof(G_D[ms]));	/* its objects go with the window's display */
}

bool ui_scope_set_open(int ms)
{
	return ms >= 0 && ms <= 1 && G_D[ms].panel != NULL && !lv_obj_has_flag(G_D[ms].panel, LV_OBJ_FLAG_HIDDEN);
}

void ui_scope_set_update(const struct link_view *v)
{
	for (int ms = 0; ms < 2; ms++) {
		struct dialog *d = &G_D[ms];

		if (d->panel == NULL)
			continue;
		update_edges(d, v);		/* reads go on while hidden */
		if (ui_scope_set_open(ms))
			update_general(d, ms, v);
	}
}
