// SPDX-License-Identifier: GPL-3.0-or-later
//
// The C4FM window. See ui_c4fm.h.
//

#include "ui/ui_c4fm.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include "app/c4fm_txtest.h"
#include "core/c4fm.h"
#include "ui/ui_sdl.h"
#include "ui/ui_theme.h"
#include "ui/ui_widgets.h"

#define C_PAD		8
#define C_GREEN		0x4caf50
#define C_AMBER		0xffb020
#define C_LIST_Y	154
#define C_LIST_H	150
#define C_TEST_Y	334
#define C_COLS		5

// The choice, kept while the window comes and goes
static struct {
	int rx;
	bool keep;		/* REMEMBER FOR THIS RIG */
} G_SEL = { 0, false };

static struct {
	bool open;
	lv_display_t *disp;
	uint32_t win_id;
	lv_indev_t *mouse;

	//
	// Widgets
	//
	lv_obj_t *btn_rx[2];		/* MAIN / SUB */
	lv_obj_t *btn_on;
	lv_obj_t *keep;			/* REMEMBER FOR THIS RIG */
	lv_obj_t *sync;			/* SYNC: green in sync */
	lv_obj_t *mode;
	lv_obj_t *ber;
	lv_obj_t *level;
	lv_obj_t *dgid;
	lv_obj_t *overs;
	lv_obj_t *call;			/* DE and the call sign */
	lv_obj_t *via;
	lv_obj_t *to;
	lv_obj_t *list;			/* HEARD */
	uint32_t list_shown;		/* the heard list's change shown */
	lv_obj_t *note;

	//
	// TEST TX
	//
	lv_obj_t *btn_test;
	lv_obj_t *test_level;
	lv_obj_t *test_fmd;
	lv_obj_t *test_inv;
	lv_obj_t *test_de;
} G;

//
// Buttons
//

static void show_choice(void)
{
	struct c4fm_status st;

	c4fm_get(&st);
	for (int i = 0; i < 2; i++)
		ui_button_set_led(G.btn_rx[i], G_SEL.rx == i);
	ui_button_set_led(G.btn_on, st.running);
}

static void on_rx(lv_event_t *e)
{
	struct c4fm_status st;

	G_SEL.rx = (int)(intptr_t)lv_event_get_user_data(e);
	c4fm_get(&st);
	if (st.running && st.rx != G_SEL.rx)
		c4fm_start(G_SEL.rx);
	show_choice();
}

static void on_on(lv_event_t *e)
{
	struct c4fm_status st;

	(void)e;
	c4fm_get(&st);
	if (st.running)
		c4fm_stop();
	else
		c4fm_start(G_SEL.rx);
	show_choice();
}

static void on_keep(lv_event_t *e)
{
	(void)e;
	G_SEL.keep = lv_obj_has_state(G.keep, LV_STATE_CHECKED);
}

static void on_clear(lv_event_t *e)
{
	(void)e;
	c4fm_heard_clear();
}

static void on_test(lv_event_t *e)
{
	(void)e;
	c4fm_txtest_press();
}

static void on_test_level(lv_event_t *e)
{
	c4fm_txtest_set_level(c4fm_txtest_level() + (int)(intptr_t)lv_event_get_user_data(e));
}

static void on_test_fmd(lv_event_t *e)
{
	(void)e;
	c4fm_txtest_set_fm_d(lv_obj_has_state(G.test_fmd, LV_STATE_CHECKED));
}

static void on_test_inv(lv_event_t *e)
{
	(void)e;
	c4fm_txtest_set_invert(lv_obj_has_state(G.test_inv, LV_STATE_CHECKED));
}

static void on_test_de(lv_event_t *e)
{
	(void)e;
	c4fm_txtest_set_deemph(lv_obj_has_state(G.test_de, LV_STATE_CHECKED));
}

void ui_c4fm_store(struct conn_c4fm *p)
{
	struct c4fm_status st;

	memset(p, 0, sizeof(*p));
	if (!G_SEL.keep)
		return;
	c4fm_get(&st);
	p->keep = true;
	p->sub = G_SEL.rx == 1;
	p->receive = st.running;
}

void ui_c4fm_restore(const struct conn_c4fm *p)
{
	G_SEL.keep = p->keep;
	G_SEL.rx = p->sub ? 1 : 0;
	c4fm_stop();
	if (p->receive)
		c4fm_start(G_SEL.rx);
	if (G.open) {
		lv_obj_set_state(G.keep, LV_STATE_CHECKED, G_SEL.keep);
		show_choice();
	}
}

//
// Window
//

static lv_obj_t *mono(lv_obj_t *scr, int x, int y, const char *text)
{
	return ui_text(scr, x, y, text, UI_F_CALL_TEXT, UI_C_LCD_DIM);
}

static void build_list(lv_obj_t *scr)
{
	static const char *const C_HEAD[C_COLS] = { "UTC", "CALL", "MODE", "VIA", "SECONDS" };
	static const int32_t C_COLW[C_COLS] = { 88, 118, 74, 118, 88 };
	lv_obj_t *b;

	ui_text(scr, C_PAD, C_LIST_Y - 20, "HEARD", UI_F_TEXT, UI_C_PANEL_TITLE);
	b = ui_button(scr, UI_C4FM_W - C_PAD - 72, C_LIST_Y - 24, 72, 20, "CLEAR", false);
	ui_button_on_click(b, on_clear, NULL);
	G.list = lv_table_create(scr);
	lv_obj_set_pos(G.list, C_PAD, C_LIST_Y);
	lv_obj_set_size(G.list, UI_C4FM_W - 2 * C_PAD, C_LIST_H);
	lv_table_set_column_count(G.list, C_COLS);
	for (uint32_t c = 0; c < C_COLS; c++) {
		lv_table_set_column_width(G.list, c, C_COLW[c]);
		lv_table_set_cell_value(G.list, 0, c, C_HEAD[c]);
	}
	lv_obj_set_style_text_font(G.list, UI_F_CALL_TEXT, LV_PART_ITEMS);
	lv_obj_set_style_text_color(G.list, lv_color_hex(UI_C_LCD_TEXT), LV_PART_ITEMS);
	lv_obj_set_style_bg_color(G.list, lv_color_hex(UI_C_LCD_BG), LV_PART_MAIN);
	lv_obj_set_style_bg_color(G.list, lv_color_hex(UI_C_LCD_BG), LV_PART_ITEMS);
	lv_obj_set_style_border_color(G.list, lv_color_hex(UI_C_PANEL_BORDER), LV_PART_MAIN);
	lv_obj_set_style_border_width(G.list, 1, LV_PART_MAIN);
	lv_obj_set_style_border_width(G.list, 0, LV_PART_ITEMS);
	lv_obj_set_style_pad_ver(G.list, 2, LV_PART_ITEMS);
	lv_obj_set_style_pad_hor(G.list, 6, LV_PART_ITEMS);
	G.list_shown = UINT32_MAX;
}

static lv_obj_t *check(lv_obj_t *scr, int x, int y, const char *text, bool on, lv_event_cb_t cb)
{
	lv_obj_t *c = lv_checkbox_create(scr);

	lv_checkbox_set_text(c, text);
	lv_obj_set_pos(c, x, y);
	lv_obj_set_style_text_font(c, UI_F_SMALL, 0);
	lv_obj_set_style_text_color(c, lv_color_hex(UI_C_LCD_TEXT), 0);
	lv_obj_set_style_pad_all(c, 2, LV_PART_INDICATOR);
	lv_obj_set_state(c, LV_STATE_CHECKED, on);
	lv_obj_add_event_cb(c, cb, LV_EVENT_VALUE_CHANGED, NULL);
	return c;
}

// TEST TX: it transmits; LEVEL sets the deviation
static void build_test(lv_obj_t *scr)
{
	lv_obj_t *b;

	G.btn_test = ui_button(scr, C_PAD, C_TEST_Y, 84, 24, "TEST TX", true);
	ui_button_on_click(G.btn_test, on_test, NULL);
	ui_text(scr, C_PAD + 94, C_TEST_Y + 5, "LEVEL", UI_F_SMALL, UI_C_LCD_DIM);
	b = ui_button(scr, C_PAD + 134, C_TEST_Y, 24, 24, "-", false);
	ui_button_on_click(b, on_test_level, (void *)(intptr_t)-1);
	G.test_level = mono(scr, C_PAD + 162, C_TEST_Y + 4, "");
	lv_obj_set_style_text_color(G.test_level, lv_color_hex(UI_C_LCD_TEXT), 0);
	b = ui_button(scr, C_PAD + 210, C_TEST_Y, 24, 24, "+", false);
	ui_button_on_click(b, on_test_level, (void *)(intptr_t)1);
	G.test_fmd = check(scr, C_PAD + 246, C_TEST_Y + 3, "FM-D", c4fm_txtest_fm_d(), on_test_fmd);
	G.test_inv = check(scr, C_PAD + 314, C_TEST_Y + 3, "INVERT", c4fm_txtest_invert(), on_test_inv);
	G.test_de = check(scr, C_PAD + 394, C_TEST_Y + 3, "DE-EMPHASIS", c4fm_txtest_deemph(), on_test_de);
}

static void build(lv_obj_t *scr)
{
	G.btn_rx[0] = ui_button(scr, C_PAD, 8, 64, 24, "MAIN", true);
	G.btn_rx[1] = ui_button(scr, C_PAD + 70, 8, 64, 24, "SUB", true);
	for (int i = 0; i < 2; i++)
		ui_button_on_click(G.btn_rx[i], on_rx, (void *)(intptr_t)i);
	G.btn_on = ui_button(scr, UI_C4FM_W - C_PAD - 96, 8, 96, 24, "RECEIVE", true);
	ui_button_on_click(G.btn_on, on_on, NULL);
	G.keep = check(scr, C_PAD + 156, 11, "REMEMBER FOR THIS RIG", G_SEL.keep, on_keep);

	// Status: fixed places and widths, nothing moves as the values change
	// (monospace, 7.2 px a character; the texts always as wide as their longest)
	G.sync = mono(scr, C_PAD, 48, "SYNC");
	G.mode = mono(scr, C_PAD + 42, 48, "");
	G.ber = mono(scr, C_PAD + 127, 48, "");
	G.level = mono(scr, C_PAD + 219, 48, "");
	G.dgid = mono(scr, C_PAD + 318, 48, "");
	G.overs = mono(scr, C_PAD + 432, 48, "");
	G.call = ui_text(scr, C_PAD, 74, "", UI_F_CALL_MODE, UI_C_LCD_TEXT);
	lv_obj_set_width(G.call, 240);
	G.via = ui_text(scr, C_PAD + 260, 72, "", UI_F_CALL_TEXT, UI_C_LCD_TEXT);
	G.to = ui_text(scr, C_PAD + 260, 90, "", UI_F_CALL_TEXT, UI_C_LCD_TEXT);
	build_list(scr);
	G.note = ui_text(scr, C_PAD, C_LIST_Y + C_LIST_H + 8, "", UI_F_SMALL, UI_C_LCD_DIM);
	lv_obj_set_width(G.note, UI_C4FM_W - 2 * C_PAD);
	lv_label_set_long_mode(G.note, LV_LABEL_LONG_CLIP);
	build_test(scr);
	show_choice();
}

static void c4fm_fit(lv_display_t *disp, int32_t w, int32_t h, void *user)
{
	(void)disp;
	(void)w;
	(void)h;
	(void)user;
}

bool ui_c4fm_open(void)
{
	SDL_Window *sw;
	lv_obj_t *scr;

	if (G.open)
		return true;
	memset(&G, 0, sizeof(G));
	G.disp = lv_sdl_window_create(UI_C4FM_W, UI_C4FM_H);
	if (G.disp == NULL)
		return false;
	G.open = true;
	lv_sdl_window_set_title(G.disp, "C4FM");
	ui_sdl_scalable(G.disp, UI_C4FM_W, UI_C4FM_H, c4fm_fit, NULL);
	sw = SDL_RenderGetWindow(lv_sdl_window_get_renderer(G.disp));
	G.win_id = sw != NULL ? SDL_GetWindowID(sw) : 0;
	ui_sdl_owned(sw);	/* above the main window */

	G.mouse = lv_sdl_mouse_create();
	if (G.mouse != NULL)
		lv_indev_set_display(G.mouse, G.disp);
	scr = lv_display_get_screen_active(G.disp);
	lv_obj_set_style_bg_color(scr, lv_color_hex(UI_C_LCD_BG), 0);
	lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
	lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
	build(scr);
	return true;
}

// Closing the window leaves the receiver as it is: decoding goes on without it
void ui_c4fm_close(void)
{
	if (!G.open)
		return;
	if (G.mouse != NULL)
		lv_indev_delete(G.mouse);
	ui_sdl_forget(G.disp);
	lv_display_delete(G.disp);
	memset(&G, 0, sizeof(G));
}

bool ui_c4fm_is_open(void)
{
	return G.open;
}

bool ui_c4fm_window(uint32_t sdl_window_id)
{
	return G.open && sdl_window_id != 0 && sdl_window_id == G.win_id;
}

bool ui_c4fm_position(int *x, int *y)
{
	SDL_Window *sw = G.open ? SDL_GetWindowFromID(G.win_id) : NULL;

	if (sw == NULL)
		return false;
	SDL_GetWindowPosition(sw, x, y);
	return true;
}

bool ui_c4fm_size(int *w, int *h)
{
	if (!G.open)
		return false;
	ui_sdl_get_size(G.disp, w, h);
	return *w > 0 && *h > 0;
}

void ui_c4fm_place(int x, int y, int w, int h)
{
	SDL_Window *sw = G.open ? SDL_GetWindowFromID(G.win_id) : NULL;

	if (sw == NULL)
		return;
	SDL_SetWindowPosition(sw, x, y);
	ui_sdl_set_size(G.disp, w, h);
}

//
// Status
//

static void set_text(lv_obj_t *l, const char *t)
{
	if (strcmp(lv_label_get_text(l), t) != 0)
		lv_label_set_text(l, t);
}

static void set_cell(uint32_t row, uint32_t col, const char *t)
{
	const char *now = lv_table_get_cell_value(G.list, row, col);

	if (now == NULL || strcmp(now, t) != 0)
		lv_table_set_cell_value(G.list, row, col, t);
}

static void show_list(uint32_t seq)
{
	const int n = c4fm_heard_count();

	if (G.list_shown == seq)
		return;
	G.list_shown = seq;
	if (lv_table_get_row_count(G.list) != (uint32_t)n + 1)
		lv_table_set_row_count(G.list, (uint32_t)n + 1);
	for (int i = 0; i < n; i++) {
		const uint32_t row = (uint32_t)i + 1;
		struct c4fm_heard h;
		struct tm tm;
		char t[24] = "";

		if (!c4fm_heard_get(i, &h))
			break;
		if (gmtime_r(&h.at, &tm) != NULL)
			strftime(t, sizeof(t), "%H:%M:%S", &tm);
		set_cell(row, 0, t);
		set_cell(row, 1, h.call);
		set_cell(row, 2, h.mode);
		set_cell(row, 3, h.via);
		snprintf(t, sizeof(t), "%5.1f", (double)h.ms / 1000.0);
		set_cell(row, 4, t);
	}
}

static void show_signal(const struct c4fm_status *st)
{
	char t[48];

	lv_obj_set_style_text_color(G.sync, lv_color_hex(st->sync ? C_GREEN : UI_C_LCD_DIM), 0);
	snprintf(t, sizeof(t), "MODE %-4s", st->sync && st->mode[0] != '\0' ? st->mode : "--");
	set_text(G.mode, t);
	if (st->sync)
		snprintf(t, sizeof(t), "BER %4.1f %%", (double)(st->ber > 99.0f ? 99.0f : st->ber));
	else
		snprintf(t, sizeof(t), "BER   -- %%");
	set_text(G.ber, t);
	if (st->running && st->audio)
		snprintf(t, sizeof(t), "AUDIO %3.0f dB", (double)(st->level_db < -99.0f ? -99.0f : st->level_db));
	else
		snprintf(t, sizeof(t), "AUDIO  -- dB");
	set_text(G.level, t);
	if (st->sync)
		snprintf(t, sizeof(t), "DG-ID %02d %-3s", st->dgid, st->voip ? "NET" : "");
	else
		snprintf(t, sizeof(t), "DG-ID --");
	set_text(G.dgid, t);
	if (st->running && st->overs > 0)
		snprintf(t, sizeof(t), "OVERS %3u", (unsigned int)st->overs);
	else
		t[0] = '\0';
	set_text(G.overs, t);

	// The over's call signs, dimmed when it has ended, kept until the next
	if (st->running && st->src[0] != '\0')
		snprintf(t, sizeof(t), "DE %s", st->src);
	else
		t[0] = '\0';
	set_text(G.call, t);
	for (size_t i = 0; i < 3; i++) {
		lv_obj_t *const l[3] = { G.call, G.via, G.to };

		lv_obj_set_style_text_color(l[i], lv_color_hex(st->sync ? UI_C_LCD_TEXT : UI_C_LCD_DIM), 0);
	}
	t[0] = '\0';
	if (st->running && st->src[0] != '\0')
		snprintf(t, sizeof(t), "VIA %s", st->down[0] != '\0' ? st->down : "-");
	set_text(G.via, t);
	if (t[0] != '\0')
		snprintf(t, sizeof(t), "TO  %s", st->dst[0] != '\0' ? st->dst : "ALL");
	set_text(G.to, t);
}

void ui_c4fm_update(const struct link_view *v)
{
	struct c4fm_status st;
	char t[160];
	char warn[48];
	char test[160];
	bool bad;
	const char *mode = "";
	const char *where;
	bool amber = true;	/* something to do */

	if (!G.open)
		return;
	c4fm_get(&st);
	where = st.rx == 0 ? "MAIN" : "SUB";
	if (v->connected) {
		const int i = link_rx_index(&v->radio, st.rx);

		if (i >= 0 && i < RADIO_MAX_RX && v->radio.rx[i].mode[0].valid)
			mode = v->radio.rx[i].mode[0].name;
	}
	ui_button_set_led(G.btn_on, st.running);
	ui_button_set_led(G.btn_test, c4fm_txtest_running());
	snprintf(t, sizeof(t), "%3d dB", c4fm_txtest_level());
	set_text(G.test_level, t);
	show_signal(&st);
	show_list(st.heard_seq);

	if (!st.running) {
		amber = false;
		snprintf(t, sizeof(t), "RECEIVE: C4FM on %s, the speech in place of its audio (FM, FIL1)%s",
			G_SEL.rx == 0 ? "MAIN" : "SUB", c4fm_has_voice() ? "" : "; no speech: built without mbelib");
	} else if (!v->connected) {
		amber = false;
		t[0] = '\0';	/* no rig: the main window says so (2027-01-02) */
	} else if (c4fm_mode_warning(mode, warn, sizeof(warn))) {
		snprintf(t, sizeof(t), "C4FM on %s %s", where, warn);
	} else if (!st.audio) {
		snprintf(t, sizeof(t), "C4FM on %s: no audio from the rig", where);
	} else if (st.sync && st.voice && !c4fm_has_voice()) {
		snprintf(t, sizeof(t), "C4FM on %s: decoding, no speech: built without mbelib", where);
	} else if (st.sync && st.dev_hz > 0.0f) {
		// From the IF: how cleanly it is sent (2027-01-02), for a transmit test heard on another rig
		amber = false;
		snprintf(t, sizeof(t), "C4FM on %s: deviation %4.2f kHz (2.70), symbol error %2.0f %%%s (the 12 kHz IF)", where,
			(double)st.dev_hz / 1000.0, (double)st.err_pct, st.inverted ? ", inverted" : "");
	} else if (st.sync) {
		amber = false;
		snprintf(t, sizeof(t), "C4FM on %s: %s%s", where, st.voice || st.mode[0] == '\0' ? "decoding" : "data, no speech",
			st.is_if ? " (the rig's 12 kHz IF)" : "");
	} else {
		amber = false;
		snprintf(t, sizeof(t), "C4FM on %s: waiting for a signal%s", where,
			st.is_if ? " (the rig's 12 kHz IF: analog FM is not heard)" : "");
	}
	// The transmit test has the line while it runs and a while after
	bad = c4fm_txtest_note(test, sizeof(test));
	if (test[0] != '\0' && (c4fm_txtest_running() || !st.sync)) {
		snprintf(t, sizeof(t), "%s", test);
		amber = bad;
	}
	set_text(G.note, t);
	lv_obj_set_style_text_color(G.note, lv_color_hex(amber ? C_AMBER : UI_C_LCD_DIM), 0);
}
