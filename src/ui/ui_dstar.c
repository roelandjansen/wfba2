// SPDX-License-Identifier: GPL-3.0-or-later
//
// The D-STAR window. See ui_dstar.h.
//

#include "ui/ui_dstar.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include "ui/ui_sdl.h"
#include "ui/ui_theme.h"
#include "ui/ui_widgets.h"

#define C_PAD		8
#define C_LCD_Y		32
#define C_LCD_H		112
#define C_KEYS_Y	154
#define C_ROW_Y		190
#define C_ROW_STEP	36
#define C_AMBER		0xffb000
#define C_ACC_Y		(C_ROW_Y + 3 * C_ROW_STEP)	/* R1 REPEATER: access repeaters (core addition 79) */
#define C_RX_Y		376	/* the receive panel (2026-12-11); 36 lower for R1 REPEATER (2026-12-16) */
#define C_RX_H		152	/* + the GPS lines (addition 70) */
#define C_GREEN		0x4caf50
#define C_CELL_FONT	UI_F_CALL_MODE
#define C_HIST_Y	(C_RX_Y + C_RX_H + 26)	/* RX history (2026-12-23), under the receive panel */
#define C_HIST_H	196
#define C_HIST_MAX	100		/* entries kept, newest first */
#define C_HIST_REPEAT_MS	3000	/* busy again without a new caller this long: the same station again */

// The route keys, left to right
static const struct {
	const char *text;
	enum dv_route kind;
} C_KEYS[] = {
	{ "LOCAL CQ", DV_LOCAL }, { "GW CQ", DV_GATEWAY }, { "ECHO", DV_ECHO }, { "INFO", DV_INFO },
	{ "UNLINK", DV_UNLINK },
};
#define C_N_KEYS	(sizeof(C_KEYS) / sizeof(C_KEYS[0]))

// The rows with a target: what they set, their book list, captions
static const struct {
	const char *caption;
	const char *key;
	const char *hint;
	enum dv_route kind;
	enum dv_list list;
} C_ROWS[] = {
	{ "REFLECTOR", "LINK", "REF030 C", DV_LINK, DV_LIST_REF },
	{ "REPEATER", "ROUTE", "PI1ALK B", DV_REPEATER, DV_LIST_RPT },
	{ "CALL", "CALL", "PA3XYZ", DV_CALL, DV_LIST_CALL },
};
#define C_N_ROWS	(sizeof(C_ROWS) / sizeof(C_ROWS[0]))

// The book: kept apart from the window, which comes and goes
static struct {
	struct dv_book *book;
	struct dv_access_book *acc;	/* access repeaters (core addition 79) */
	void (*changed)(void);
	uint32_t seq;			/* changes with the book */
	char learned[3][DV_FIELD + 1];	/* UR / R1 / R2 last learned from */
} G_BOOK;


// RX history (2026-12-23): every caller heard, newest first, kept apart from the window (it
// fills while that is closed too) for the session. A new caller (rx_seq) is an entry; the
// same station again gives no new caller, so the RX status going busy without one for
// C_HIST_REPEAT_MS is an entry too. Its message is put in when it comes after the call
struct hist_entry {
	char utc[9];			/* HH:MM:SS */
	char call[DV_FIELD + 1];
	char note[5];
	char ur[DV_FIELD + 1];
	char r1[DV_FIELD + 1];
	char msg[21];
};

static struct {
	struct hist_entry e[C_HIST_MAX];
	int n;
	uint32_t seq;			/* rx_seq of the newest entry */
	bool busy_was;
	uint32_t busy_from;		/* lv_tick_get() the status went busy without a new caller, 0 none */
	uint32_t changes;		/* bumped with each change: the table again */
} G_HIST;
static struct {
	bool open;
	lv_display_t *disp;
	uint32_t win_id;
	lv_indev_t *mouse;
	lv_indev_t *kbd;
	lv_group_t *group;
	int32_t w;
	int32_t h;

	//
	// Widgets
	//
	lv_obj_t *my;
	lv_obj_t *note;
	lv_obj_t *cell[3][DV_FIELD];	/* UR, R1, R2 */
	lv_obj_t *route;
	lv_obj_t *via;
	lv_obj_t *msg;
	lv_obj_t *key[C_N_KEYS];
	lv_obj_t *ta[C_N_ROWS];
	lv_obj_t *dd[C_N_ROWS];
	lv_obj_t *row_key[C_N_ROWS];
	lv_obj_t *acc_dd;		/* R1 REPEATER: the learned access repeaters */
	lv_obj_t *acc_key;
	lv_obj_t *status;

	// Received (libx6100_app addition 69): the caller and UR in cells, its note, RPT1 / RPT2,
	// the message, when it was heard
	lv_obj_t *rx_box;
	lv_obj_t *rx_cell[2][DV_FIELD];	/* caller, UR */
	lv_obj_t *rx_note;
	lv_obj_t *rx_rpt;
	lv_obj_t *rx_msg;
	lv_obj_t *rx_age;
	lv_obj_t *rx_reply;		/* REPLY: UR the last caller (2026-12-14) */
	lv_obj_t *rx_gps;		/* addition 70: locator, position, altitude, course / speed, time */
	lv_obj_t *rx_gps_msg;		/* its GPS message */
	uint32_t rx_seq;
	uint32_t rx_from;		/* lv_tick_get() last heard */

	lv_obj_t *hist;			/* RX history table (2026-12-23) */
	uint32_t hist_shown;		/* G_HIST.changes the table has */
	uint32_t seq_shown;		/* the book as the drop-downs have it */
	bool usable;			/* connected, the rig sets UR / R1 / R2, a repeater in R1 */
} G;

//
// Helpers
//

static void say(const char *text)
{
	if (G.open)
		lv_label_set_text(G.status, text);
}

// One 8-character field in its cells: each character in a cell as wide as a W, so
// nothing moves as the text changes (as the rig's DV screen)
static void show_field(lv_obj_t *const cells[DV_FIELD], const char *text, bool valid)
{
	for (size_t i = 0; i < DV_FIELD; i++) {
		char s[2] = { valid && text[i] != '\0' ? text[i] : '-', '\0' };

		if (strcmp(lv_label_get_text(cells[i]), s) != 0)
			lv_label_set_text(cells[i], s);
	}
}

// The text of a row's field, trimmed of spaces at both ends
static void row_text(size_t row, char *out, size_t size)
{
	const char *t = lv_textarea_get_text(G.ta[row]);
	size_t n;

	while (*t == ' ')
		t++;
	snprintf(out, size, "%s", t);
	n = strlen(out);
	while (n > 0 && out[n - 1] == ' ')
		out[--n] = '\0';
}

static void book_changed(void)
{
	G_BOOK.seq++;
	if (G_BOOK.changed != NULL)
		G_BOOK.changed();
}

// A route set: what went wrong, if anything
static void routed(int rc, enum dv_route kind, const char *target)
{
	char t[96];

	if (rc == -1)
		say("No repeater in R1 yet: pick one on the rig (DR), it shows here");
	else if (rc == -2)
		say("Does not fit: a reflector as REF030 C, a repeater as PI1ALK B, a call");
	else if (rc != 0)
		say("Not sent");
	else {
		snprintf(t, sizeof(t), "%s%s%s set", dv_route_name(kind), target != NULL ? " " : "",
			target != NULL ? target : "");
		say(t);
	}
}

//
// Keys
//

static void on_key(lv_event_t *e)
{
	const size_t i = (size_t)(uintptr_t)lv_event_get_user_data(e);

	routed(link_dv_route(C_KEYS[i].kind, NULL), C_KEYS[i].kind, NULL);
}

static void on_row_key(lv_event_t *e)
{
	const size_t row = (size_t)(uintptr_t)lv_event_get_user_data(e);
	char t[32];
	int rc;

	row_text(row, t, sizeof(t));
	if (t[0] == '\0') {
		say("Type it, or pick one from the list beside it");
		return;
	}
	rc = link_dv_route(C_ROWS[row].kind, t);
	routed(rc, C_ROWS[row].kind, t);
	if (rc == 0 && G_BOOK.book != NULL) {
		char f[DV_FIELD + 1];
		char module = t[strlen(t) - 1];

		// Kept as the book has them: "REF030 C", "PI1ALK B" (the module 8th), a call
		if (C_ROWS[row].kind != DV_CALL && strlen(t) < DV_FIELD) {
			char call[DV_FIELD + 1];

			snprintf(call, sizeof(call), "%.*s", (int)strlen(t) - 1, t);
			while (strlen(call) > 0 && call[strlen(call) - 1] == ' ')
				call[strlen(call) - 1] = '\0';
			dv_field(f, call);
			f[7] = module;
		} else {
			dv_field(f, t);
		}
		if (dv_book_add(G_BOOK.book, C_ROWS[row].list, f))
			book_changed();
	}
}

// REPLY (2026-12-14, as x6100_trx and the app): UR the last caller, through the gateway;
// the call into the book. Only a caller heard while connected (update_rx enables it)
static char G_REPLY[DV_FIELD + 1];

static void on_reply(lv_event_t *e)
{
	char f[DV_FIELD + 1];
	int rc;

	(void)e;
	if (G_REPLY[0] == '\0')
		return;
	rc = link_dv_route(DV_CALL, G_REPLY);
	routed(rc, DV_CALL, G_REPLY);
	if (rc == 0 && G_BOOK.book != NULL) {
		dv_field(f, G_REPLY);
		if (dv_book_add(G_BOOK.book, DV_LIST_CALL, f))
			book_changed();
	}
}

// USE (core addition 79): the rig to the access repeater picked, its frequency and shift,
// R1 / R2 with the route in use kept
static void on_acc_key(lv_event_t *e)
{
	const uint32_t i = lv_dropdown_get_selected(G.acc_dd);
	char t[96];
	char a[48];
	int rc;

	(void)e;
	if (G_BOOK.acc == NULL || G_BOOK.acc->n == 0 || i >= (uint32_t)G_BOOK.acc->n)
		return;
	dv_access_text(&G_BOOK.acc->e[i], a, sizeof(a));
	rc = link_dv_access(&G_BOOK.acc->e[i]);
	if (rc == -2)
		say("Select MAIN first: the rig transmits DV on MAIN");
	else if (rc != 0)
		say("Not sent");
	else {
		snprintf(t, sizeof(t), "To %s", a);
		say(t);
	}
}

static void on_pick(lv_event_t *e)
{
	const size_t row = (size_t)(uintptr_t)lv_event_get_user_data(e);
	char t[DV_FIELD + 4];

	lv_dropdown_get_selected_str(G.dd[row], t, sizeof(t));
	if (strcmp(t, "-") != 0)
		lv_textarea_set_text(G.ta[row], t);
}

static void on_field_focus(lv_event_t *e)
{
	lv_group_focus_obj(lv_event_get_target(e));
}

//
// Layout
//

static void fill_lists(void)
{
	char opts[DV_BOOK_N * (DV_FIELD + 1) + 4];

	if (G_BOOK.book == NULL)
		return;
	for (size_t row = 0; row < C_N_ROWS; row++) {
		const enum dv_list l = C_ROWS[row].list;
		size_t n = 0;

		opts[0] = '\0';
		for (int i = 0; i < G_BOOK.book->n[l]; i++)
			n += (size_t)snprintf(opts + n, sizeof(opts) - n, "%s%s", i > 0 ? "\n" : "",
				G_BOOK.book->e[l][i]);
		lv_dropdown_set_options(G.dd[row], opts[0] != '\0' ? opts : "-");
	}
	// The access repeaters, as "PI1UTR B  430.4750 -7.6"
	if (G.acc_dd != NULL) {
		char a[DV_ACCESS_N * 48];
		size_t n = 0;

		a[0] = '\0';
		for (int i = 0; G_BOOK.acc != NULL && i < G_BOOK.acc->n; i++) {
			char t[48];

			dv_access_text(&G_BOOK.acc->e[i], t, sizeof(t));
			n += (size_t)snprintf(a + n, sizeof(a) - n, "%s%s", i > 0 ? "\n" : "", t);
		}
		lv_dropdown_set_options(G.acc_dd, a[0] != '\0' ? a : "none learned yet: pick one on the rig (DR)");
	}
	G.seq_shown = G_BOOK.seq;
}


//
// RX history (2026-12-23)
//

// A field as shown in the table: trailing spaces off
static void hist_copy(char *out, size_t size, const char *in)
{
	size_t k;

	snprintf(out, size, "%s", in);
	for (k = strlen(out); k > 0 && out[k - 1] == ' '; k--)
		out[k - 1] = '\0';
}

static void hist_add(const struct link_view *v)
{
	struct hist_entry *h;
	const time_t now = time(NULL);
	struct tm tm;

	if (G_HIST.n < C_HIST_MAX)
		G_HIST.n++;
	memmove(&G_HIST.e[1], &G_HIST.e[0], (size_t)(G_HIST.n - 1) * sizeof(G_HIST.e[0]));
	h = &G_HIST.e[0];
	memset(h, 0, sizeof(*h));
	if (gmtime_r(&now, &tm) != NULL)
		strftime(h->utc, sizeof(h->utc), "%H:%M:%S", &tm);
	hist_copy(h->call, sizeof(h->call), v->radio.dv.rx_call);
	hist_copy(h->note, sizeof(h->note), v->radio.dv.rx_note);
	hist_copy(h->ur, sizeof(h->ur), v->radio.dv.rx_ur);
	hist_copy(h->r1, sizeof(h->r1), v->radio.dv.rx_r1);
	if (v->radio.dv.rx_msg_valid)
		hist_copy(h->msg, sizeof(h->msg), v->radio.dv.rx_msg);
	G_HIST.changes++;
}

// Each pass, the window open or not: a new caller, the same one again, a message late
static void hist_follow(const struct link_view *v, bool on)
{
	const bool heard = on && v->radio.dv.rx_valid && v->radio.dv.rx_seq != 0 && v->radio.dv.rx_seen;
	const int st = on && v->radio.dv.rx_status.valid ? v->radio.dv.rx_status.value : 0;
	const bool busy = (st & (RADIO_DV_RX_VOICE | RADIO_DV_RX_SIGNAL)) != 0;

	if (!heard) {
		G_HIST.busy_was = busy;
		G_HIST.busy_from = 0;
		return;
	}
	if (v->radio.dv.rx_seq != G_HIST.seq) {
		G_HIST.seq = v->radio.dv.rx_seq;
		G_HIST.busy_from = 0;
		hist_add(v);
	} else if (busy && !G_HIST.busy_was) {
		G_HIST.busy_from = lv_tick_get() != 0 ? lv_tick_get() : 1;
	} else if (G_HIST.busy_from != 0 && lv_tick_elaps(G_HIST.busy_from) >= C_HIST_REPEAT_MS) {
		G_HIST.busy_from = 0;
		hist_add(v);	/* no new caller came: the same station again */
	}
	G_HIST.busy_was = busy;

	// The message, when it came after the call
	if (G_HIST.n > 0 && G_HIST.e[0].msg[0] == '\0' && v->radio.dv.rx_msg_valid && v->radio.dv.rx_msg[0] != '\0' &&
			v->radio.dv.rx_seq == G_HIST.seq) {
		hist_copy(G_HIST.e[0].msg, sizeof(G_HIST.e[0].msg), v->radio.dv.rx_msg);
		G_HIST.changes++;
	}
}

static void hist_show(void)
{
	if (G.hist == NULL || G.hist_shown == G_HIST.changes)
		return;
	G.hist_shown = G_HIST.changes;
	lv_table_set_row_count(G.hist, (uint32_t)G_HIST.n + 1);
	for (int i = 0; i < G_HIST.n; i++) {
		const struct hist_entry *h = &G_HIST.e[i];
		const uint32_t row = (uint32_t)i + 1;
		char call[DV_FIELD + 8];

		snprintf(call, sizeof(call), "%s%s%s", h->call, h->note[0] != '\0' ? "/" : "", h->note);
		lv_table_set_cell_value(G.hist, row, 0, h->utc);
		lv_table_set_cell_value(G.hist, row, 1, call);
		lv_table_set_cell_value(G.hist, row, 2, h->ur);
		lv_table_set_cell_value(G.hist, row, 3, h->r1);
		lv_table_set_cell_value(G.hist, row, 4, h->msg);
	}
}

// A row picked: its caller into CALL, to call it back with the CALL key
static void on_hist_pick(lv_event_t *e)
{
	uint32_t row;
	uint32_t col;

	(void)e;
	lv_table_get_selected_cell(G.hist, &row, &col);
	if (row == LV_TABLE_CELL_NONE || row == 0 || (int)row > G_HIST.n || G_HIST.e[row - 1].call[0] == '\0')
		return;
	lv_textarea_set_text(G.ta[2], G_HIST.e[row - 1].call);
	say("CALL filled from the history: CALL to call back");
}

static void on_hist_clear(lv_event_t *e)
{
	(void)e;
	G_HIST.n = 0;
	G_HIST.changes++;
}
static void build(lv_obj_t *scr)
{
	lv_obj_t *lcd;
	const int32_t cw = ui_digits_width(C_CELL_FONT, "W");
	static const char *const C_TAGS[3] = { "UR", "R1", "R2" };

	ui_text(scr, C_PAD, 8, "MY", UI_F_TEXT, UI_C_LCD_DIM);
	G.my = ui_text(scr, C_PAD + 26, 6, "--------", UI_F_CALL_TAG, UI_C_LCD_TEXT);
	G.note = ui_text(scr, 0, 9, "", UI_F_SMALL, UI_C_LCD_DIM);
	lv_obj_set_width(G.note, 300);
	lv_obj_set_style_text_align(G.note, LV_TEXT_ALIGN_RIGHT, 0);
	lv_obj_set_x(G.note, UI_DSTAR_W - C_PAD - 300);

	// The rig's DV screen: UR / R1 / R2 left, the route they make and the message right
	lcd = ui_box(scr, C_PAD, C_LCD_Y, UI_DSTAR_W - 2 * C_PAD, C_LCD_H, UI_C_LCD_BG);
	lv_obj_set_style_border_color(lcd, lv_color_hex(UI_C_PANEL_BORDER), 0);
	lv_obj_set_style_border_width(lcd, 1, 0);
	for (int f = 0; f < 3; f++) {
		const int32_t y = 10 + f * 32;

		ui_text(lcd, 10, y + 6, C_TAGS[f], UI_F_TEXT, UI_C_LCD_DIM);
		for (int i = 0; i < DV_FIELD; i++) {
			lv_obj_t *l = ui_text(lcd, 40 + i * cw, y, "-", C_CELL_FONT, UI_C_LCD_TEXT);

			lv_obj_set_width(l, cw);
			lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
			G.cell[f][i] = l;
		}
	}
	G.route = ui_text(lcd, 270, 10, "", UI_F_CALL_MODE, C_AMBER);
	G.via = ui_text(lcd, 272, 40, "", UI_F_CALL_TEXT, UI_C_LCD_DIM);
	G.msg = ui_text(lcd, 272, 78, "", UI_F_CALL_TEXT, UI_C_LCD_TEXT);
	lv_obj_set_width(G.msg, UI_DSTAR_W - 2 * C_PAD - 282);
	lv_label_set_long_mode(G.msg, LV_LABEL_LONG_CLIP);

	// The route keys
	for (size_t i = 0; i < C_N_KEYS; i++) {
		G.key[i] = ui_button(scr, C_PAD + (int32_t)i * 110, C_KEYS_Y, 102, 24, C_KEYS[i].text, true);
		ui_button_on_click(G.key[i], on_key, (void *)(uintptr_t)i);
	}

	// Reflector, repeater, call: typed or picked, then their key
	for (size_t row = 0; row < C_N_ROWS; row++) {
		const int32_t y = C_ROW_Y + (int32_t)row * C_ROW_STEP;

		ui_text(scr, C_PAD, y + 7, C_ROWS[row].caption, UI_F_TEXT, UI_C_PANEL_TITLE);
		G.ta[row] = lv_textarea_create(scr);
		lv_obj_set_pos(G.ta[row], 92, y);
		lv_obj_set_size(G.ta[row], 120, 30);
		lv_textarea_set_one_line(G.ta[row], true);
		lv_textarea_set_max_length(G.ta[row], DV_FIELD);
		lv_textarea_set_accepted_chars(G.ta[row],
			"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789 /");
		lv_textarea_set_placeholder_text(G.ta[row], C_ROWS[row].hint);
		lv_obj_set_style_text_font(G.ta[row], UI_F_CALL_BUTTON, 0);
		lv_obj_set_style_pad_ver(G.ta[row], 5, 0);
		lv_obj_add_event_cb(G.ta[row], on_field_focus, LV_EVENT_CLICKED, NULL);
		if (G.group != NULL)
			lv_group_add_obj(G.group, G.ta[row]);

		G.dd[row] = lv_dropdown_create(scr);
		lv_obj_set_pos(G.dd[row], 220, y);
		lv_obj_set_size(G.dd[row], 200, 30);
		lv_obj_set_style_text_font(G.dd[row], UI_F_CALL_BUTTON, 0);
		lv_obj_set_style_pad_ver(G.dd[row], 5, 0);
		lv_dropdown_set_text(G.dd[row], "used before");
		lv_obj_add_event_cb(G.dd[row], on_pick, LV_EVENT_VALUE_CHANGED, (void *)(uintptr_t)row);

		G.row_key[row] = ui_button(scr, 430, y + 3, 122, 24, C_ROWS[row].key, true);
		ui_button_on_click(G.row_key[row], on_row_key, (void *)(uintptr_t)row);
	}

	// R1 REPEATER (core addition 79): another repeater to key into, learned with its
	// frequency and shift whenever the rig sits on one; USE takes the rig there
	ui_text(scr, C_PAD, C_ACC_Y + 7, "R1 RPT", UI_F_TEXT, UI_C_PANEL_TITLE);
	G.acc_dd = lv_dropdown_create(scr);
	lv_obj_set_pos(G.acc_dd, 92, C_ACC_Y);
	lv_obj_set_size(G.acc_dd, 328, 30);
	lv_obj_set_style_text_font(G.acc_dd, UI_F_CALL_BUTTON, 0);
	lv_obj_set_style_pad_ver(G.acc_dd, 5, 0);
	G.acc_key = ui_button(scr, 430, C_ACC_Y + 3, 122, 24, "USE", true);
	ui_button_on_click(G.acc_key, on_acc_key, NULL);
	lv_obj_add_state(G.acc_key, LV_STATE_DISABLED);

	G.status = ui_text(scr, C_PAD, C_ACC_Y + C_ROW_STEP + 4, "", UI_F_TEXT, UI_C_LCD_DIM);

	// Received (libx6100_app addition 69): FROM and UR in cells as above, the note and
	// RPT1 / RPT2 beside them, the message under them, how long ago at the top right
	{
		static const char *const C_RX_TAGS[2] = { "FROM", "UR" };

		ui_text(scr, C_PAD, C_RX_Y - 18, "RECEIVED", UI_F_TEXT, UI_C_PANEL_TITLE);
		G.rx_age = ui_text(scr, 0, C_RX_Y - 18, "", UI_F_TEXT, UI_C_LCD_DIM);
		lv_obj_set_width(G.rx_age, 300);
		lv_obj_set_style_text_align(G.rx_age, LV_TEXT_ALIGN_RIGHT, 0);
		lv_obj_set_x(G.rx_age, UI_DSTAR_W - C_PAD - 300);
		G.rx_box = ui_box(scr, C_PAD, C_RX_Y, UI_DSTAR_W - 2 * C_PAD, C_RX_H, UI_C_LCD_BG);
		lv_obj_set_style_border_color(G.rx_box, lv_color_hex(UI_C_PANEL_BORDER), 0);
		lv_obj_set_style_border_width(G.rx_box, 1, 0);
		for (int f = 0; f < 2; f++) {
			const int32_t y = 8 + f * 32;

			ui_text(G.rx_box, 6, y + 6, C_RX_TAGS[f], UI_F_TEXT, UI_C_LCD_DIM);
			for (int i = 0; i < DV_FIELD; i++) {
				lv_obj_t *l = ui_text(G.rx_box, 46 + i * cw, y, "-", C_CELL_FONT, UI_C_LCD_TEXT);

				lv_obj_set_width(l, cw);
				lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
				G.rx_cell[f][i] = l;
			}
		}
		G.rx_note = ui_text(G.rx_box, 276, 8, "", UI_F_CALL_MODE, UI_C_LCD_TEXT);
		G.rx_rpt = ui_text(G.rx_box, 278, 42, "", UI_F_CALL_TEXT, UI_C_LCD_DIM);
		G.rx_reply = ui_button(G.rx_box, UI_DSTAR_W - 2 * C_PAD - 92, 6, 82, 24, "REPLY", false);
		ui_button_on_click(G.rx_reply, on_reply, NULL);
		lv_obj_add_state(G.rx_reply, LV_STATE_DISABLED);	/* until a caller is heard while connected */
		G.rx_msg = ui_text(G.rx_box, 10, 78, "", UI_F_CALL_MODE, UI_C_LCD_TEXT);
		lv_obj_set_width(G.rx_msg, UI_DSTAR_W - 2 * C_PAD - 20);
		lv_label_set_long_mode(G.rx_msg, LV_LABEL_LONG_CLIP);
		G.rx_gps = ui_text(G.rx_box, 10, 108, "", UI_F_CALL_TEXT, UI_C_LCD_DIM);
		G.rx_gps_msg = ui_text(G.rx_box, 10, 128, "", UI_F_CALL_TEXT, UI_C_LCD_DIM);
		lv_obj_set_width(G.rx_gps, UI_DSTAR_W - 2 * C_PAD - 20);
		lv_obj_set_width(G.rx_gps_msg, UI_DSTAR_W - 2 * C_PAD - 20);
		lv_label_set_long_mode(G.rx_gps, LV_LABEL_LONG_CLIP);
		lv_label_set_long_mode(G.rx_gps_msg, LV_LABEL_LONG_CLIP);
	}

	// RX history (2026-12-23): newest first; a row's caller into CALL; CLEAR empties it
	{
		static const char *const C_HEAD[5] = { "UTC", "FROM", "UR", "R1", "MESSAGE" };
		static const int32_t C_COLW[5] = { 74, 112, 92, 92, 172 };
		lv_obj_t *b;

		ui_text(scr, C_PAD, C_HIST_Y - 20, "HISTORY", UI_F_TEXT, UI_C_PANEL_TITLE);
		b = ui_button(scr, UI_DSTAR_W - C_PAD - 72, C_HIST_Y - 24, 72, 20, "CLEAR", false);
		ui_button_on_click(b, on_hist_clear, NULL);
		G.hist = lv_table_create(scr);
		lv_obj_set_pos(G.hist, C_PAD, C_HIST_Y);
		lv_obj_set_size(G.hist, UI_DSTAR_W - 2 * C_PAD, C_HIST_H);
		lv_table_set_column_count(G.hist, 5);
		for (uint32_t c = 0; c < 5; c++) {
			lv_table_set_column_width(G.hist, c, C_COLW[c]);
			lv_table_set_cell_value(G.hist, 0, c, C_HEAD[c]);
		}
		lv_obj_set_style_text_font(G.hist, UI_F_TEXT, LV_PART_ITEMS);
		lv_obj_set_style_text_color(G.hist, lv_color_hex(UI_C_LCD_TEXT), LV_PART_ITEMS);
		lv_obj_set_style_bg_color(G.hist, lv_color_hex(UI_C_LCD_BG), LV_PART_MAIN);
		lv_obj_set_style_bg_color(G.hist, lv_color_hex(UI_C_LCD_BG), LV_PART_ITEMS);
		lv_obj_set_style_border_color(G.hist, lv_color_hex(UI_C_PANEL_BORDER), LV_PART_MAIN);
		lv_obj_set_style_border_width(G.hist, 1, LV_PART_MAIN);
		lv_obj_set_style_border_width(G.hist, 0, LV_PART_ITEMS);
		lv_obj_set_style_pad_ver(G.hist, 2, LV_PART_ITEMS);
		lv_obj_set_style_pad_hor(G.hist, 6, LV_PART_ITEMS);
		lv_obj_add_event_cb(G.hist, on_hist_pick, LV_EVENT_VALUE_CHANGED, NULL);
		G.hist_shown = G_HIST.changes - 1;	/* filled at the next update */
	}
	fill_lists();
}

static void dstar_fit(lv_display_t *disp, int32_t w, int32_t h, void *user)
{
	(void)disp;
	(void)user;
	G.w = w;
	G.h = h;
}

//
// Window
//

bool ui_dstar_open(void)
{
	SDL_Window *sw;
	lv_obj_t *scr;

	if (G.open)
		return true;
	memset(&G, 0, sizeof(G));
	G.disp = lv_sdl_window_create(UI_DSTAR_W, UI_DSTAR_H);
	if (G.disp == NULL)
		return false;
	G.open = true;
	G.w = UI_DSTAR_W;
	G.h = UI_DSTAR_H;
	lv_sdl_window_set_title(G.disp, "D-STAR");
	ui_sdl_scalable(G.disp, UI_DSTAR_W, UI_DSTAR_H, dstar_fit, NULL);
	sw = SDL_RenderGetWindow(lv_sdl_window_get_renderer(G.disp));
	G.win_id = sw != NULL ? SDL_GetWindowID(sw) : 0;
	ui_sdl_owned(sw);	/* above the main window */

	// Its own pointer and keyboard (the fields are typed in), as the CW decoder window
	G.mouse = lv_sdl_mouse_create();
	if (G.mouse != NULL)
		lv_indev_set_display(G.mouse, G.disp);
	G.group = lv_group_create();
	G.kbd = lv_sdl_keyboard_create();
	if (G.kbd != NULL) {
		lv_indev_set_display(G.kbd, G.disp);
		lv_indev_set_group(G.kbd, G.group);
	}

	scr = lv_display_get_screen_active(G.disp);
	lv_obj_set_style_bg_color(scr, lv_color_hex(UI_C_BODY_BG), 0);
	lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
	lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
	build(scr);
	return true;
}

void ui_dstar_close(void)
{
	if (!G.open)
		return;
	if (G.mouse != NULL)
		lv_indev_delete(G.mouse);
	if (G.kbd != NULL)
		lv_indev_delete(G.kbd);
	if (G.group != NULL)
		lv_group_delete(G.group);
	ui_sdl_forget(G.disp);
	lv_display_delete(G.disp);
	memset(&G, 0, sizeof(G));
}

bool ui_dstar_is_open(void)
{
	return G.open;
}

bool ui_dstar_window(uint32_t sdl_window_id)
{
	return G.open && sdl_window_id != 0 && sdl_window_id == G.win_id;
}

bool ui_dstar_position(int *x, int *y)
{
	SDL_Window *sw = G.open ? SDL_GetWindowFromID(G.win_id) : NULL;

	if (sw == NULL)
		return false;
	SDL_GetWindowPosition(sw, x, y);
	return true;
}

bool ui_dstar_size(int *w, int *h)
{
	if (!G.open)
		return false;
	ui_sdl_get_size(G.disp, w, h);
	return *w > 0 && *h > 0;
}

void ui_dstar_place(int x, int y, int w, int h)
{
	SDL_Window *sw = G.open ? SDL_GetWindowFromID(G.win_id) : NULL;

	if (sw == NULL)
		return;
	SDL_SetWindowPosition(sw, x, y);
	ui_sdl_set_size(G.disp, w, h);
}

void ui_dstar_book(struct dv_book *book, struct dv_access_book *acc, void (*changed)(void))
{
	G_BOOK.book = book;
	G_BOOK.acc = acc;
	G_BOOK.changed = changed;
	G_BOOK.seq++;
}

//
// Every pass
//

static void set_usable(bool on)
{
	if (on == G.usable)
		return;
	G.usable = on;
	for (size_t i = 0; i < C_N_KEYS; i++)
		lv_obj_set_state(G.key[i], LV_STATE_DISABLED, !on);
	for (size_t row = 0; row < C_N_ROWS; row++)
		lv_obj_set_state(G.row_key[row], LV_STATE_DISABLED, !on);
}

// The station's locator from the prefs (my_locator), or NULL
static const char *G_MY_LOC;

// The GPS / D-PRS lines (libx6100_app addition 70): the position a caller sends, its message
static void update_gps(const struct link_view *v, bool on)
{
	char t[128];
	char lat[24];
	char lon[24];
	char alt[24] = "";
	char move[40] = "";
	char when[16] = "";
	char dist[32] = "";

	if (on && v->radio.dv.gps_valid) {
		dv_coord(v->radio.dv.gps_lat, true, lat, sizeof(lat));	/* the core's, as the app and x6100_trx */
		dv_coord(v->radio.dv.gps_lon, false, lon, sizeof(lon));
		if (v->radio.dv.gps_alt_valid)
			snprintf(alt, sizeof(alt), "  %.0f m", v->radio.dv.gps_alt_m);
		if (v->radio.dv.gps_course >= 0 && v->radio.dv.gps_speed_tenths >= 0)
			snprintf(move, sizeof(move), "  %03d/%d.%d km/h", v->radio.dv.gps_course,
				v->radio.dv.gps_speed_tenths / 10, v->radio.dv.gps_speed_tenths % 10);
		if (strlen(v->radio.dv.gps_time) >= 19)
			snprintf(when, sizeof(when), "  %.8sZ", v->radio.dv.gps_time + 11);
		// Addition 71: distance and bearing from the rig's position, else from my_locator
		{
			double mlat = 0.0;
			double mlon = 0.0;
			double km = 0.0;
			int brg = 0;
			const bool rig_pos = v->radio.dv.my_pos_valid;

			if (rig_pos) {
				mlat = v->radio.dv.my_lat;
				mlon = v->radio.dv.my_lon;
			}
			if (rig_pos || (G_MY_LOC != NULL && dv_locator_pos(G_MY_LOC, &mlat, &mlon))) {
				dv_distance(mlat, mlon, v->radio.dv.gps_lat, v->radio.dv.gps_lon, &km, &brg);
				snprintf(dist, sizeof(dist), "  %.1f km %03d deg", km, brg);
			}
		}
		snprintf(t, sizeof(t), "GPS  %s%s  %s %s%s%s%s", v->radio.dv.gps_locator, dist, lat, lon, alt, move, when);
	} else {
		t[0] = '\0';
	}
	if (strcmp(lv_label_get_text(G.rx_gps), t) != 0)
		lv_label_set_text(G.rx_gps, t);
	if (on && (v->radio.dv.gps_valid || v->radio.dv.gps_msg_valid))
		snprintf(t, sizeof(t), "%s%s%s", v->radio.dv.gps_valid ? v->radio.dv.gps_call : v->radio.dv.gps_msg_call,
			v->radio.dv.gps_msg_valid && v->radio.dv.gps_msg[0] != '\0' ? ":  " : "",
			v->radio.dv.gps_msg_valid ? v->radio.dv.gps_msg : "");
	else
		t[0] = '\0';
	if (strcmp(lv_label_get_text(G.rx_gps_msg), t) != 0)
		lv_label_set_text(G.rx_gps_msg, t);
}

// The receive panel (libx6100_app addition 69): green border while the rig receives DV (the
// status: a voice call or a signal, bits 6 and 4; BK, EMR and packet loss named), the age after
static void update_rx(const struct link_view *v, bool on)
{
	// Only a caller heard while connected (2026-12-14, as the app and x6100_trx): the rig
	// keeps its last one, from when is not known; till then "nothing heard yet"
	const bool heard = on && v->radio.dv.rx_valid && v->radio.dv.rx_seq != 0 && v->radio.dv.rx_seen;
	const int st = on && v->radio.dv.rx_status.valid ? v->radio.dv.rx_status.value : 0;
	const bool busy = (st & (RADIO_DV_RX_VOICE | RADIO_DV_RX_SIGNAL)) != 0;
	char t[96];

	show_field(G.rx_cell[0], v->radio.dv.rx_call, heard);
	show_field(G.rx_cell[1], v->radio.dv.rx_ur, heard);
	snprintf(t, sizeof(t), "%s%s", heard && v->radio.dv.rx_note[0] != '\0' && v->radio.dv.rx_note[0] != ' ' ? "/" : "",
		heard ? v->radio.dv.rx_note : "");
	if (strcmp(lv_label_get_text(G.rx_note), t) != 0)
		lv_label_set_text(G.rx_note, t);
	snprintf(t, sizeof(t), "%s%s%s%s", heard ? "R1 " : "", heard ? v->radio.dv.rx_r1 : "", heard ? "   R2 " : "",
		heard ? v->radio.dv.rx_r2 : "");
	if (strcmp(lv_label_get_text(G.rx_rpt), t) != 0)
		lv_label_set_text(G.rx_rpt, t);
	snprintf(t, sizeof(t), "%s", heard && v->radio.dv.rx_msg_valid ? v->radio.dv.rx_msg : "");	/* the caller's: with it */
	if (strcmp(lv_label_get_text(G.rx_msg), t) != 0)
		lv_label_set_text(G.rx_msg, t);

	// REPLY: the caller, trimmed, when heard while connected
	{
		size_t k;

		snprintf(G_REPLY, sizeof(G_REPLY), "%s", heard ? v->radio.dv.rx_call : "");
		for (k = strlen(G_REPLY); k > 0 && G_REPLY[k - 1] == ' '; k--)
			G_REPLY[k - 1] = '\0';
		lv_obj_set_state(G.rx_reply, LV_STATE_DISABLED, G_REPLY[0] == '\0');
	}

	if (heard && (G.rx_seq != v->radio.dv.rx_seq || busy)) {
		G.rx_seq = v->radio.dv.rx_seq;
		G.rx_from = lv_tick_get();
	}
	if (!heard) {
		snprintf(t, sizeof(t), "%s", on && link_can_read("DV RX Call") ? "nothing heard yet (read in DV)" : "");
	} else if (busy) {
		snprintf(t, sizeof(t), "receiving%s%s%s", (st & RADIO_DV_RX_BK) != 0 ? "  BK" : "",
			(st & RADIO_DV_RX_EMR) != 0 ? "  EMR" : "", (st & RADIO_DV_RX_LOSS) != 0 ? "  packet loss" : "");
	} else {
		const uint32_t s = lv_tick_elaps(G.rx_from) / 1000u;

		snprintf(t, sizeof(t), "heard %um%02us ago", (unsigned int)(s / 60u), (unsigned int)(s % 60u));
	}
	if (strcmp(lv_label_get_text(G.rx_age), t) != 0)
		lv_label_set_text(G.rx_age, t);
	lv_obj_set_style_border_color(G.rx_box, lv_color_hex(busy ? C_GREEN : UI_C_PANEL_BORDER), 0);
	lv_obj_set_style_border_width(G.rx_box, busy ? 2 : 1, 0);
	update_gps(v, heard);	/* the caller's position: with it, not from before the connect */
}

void ui_dstar_update(const struct link_view *v)
{
	const bool on = v->connected && v->radio.rig_valid;
	const bool tx_known = on && v->radio.dv.tx_valid;
	char gw[DV_FIELD + 1];
	char target[DV_FIELD + 1];
	enum dv_route kind = DV_NONE;
	const struct radio_rx *rx = on ? &v->radio.rx[link_rx_index(&v->radio, 0)] : NULL;
	const bool in_dv = rx != NULL && rx->mode[0].valid && strcmp(rx->mode[0].name, "DV") == 0;
	char t[64];

	// The book learns whatever the rig transmits with, the window open or not
	if (tx_known && G_BOOK.book != NULL && (strcmp(G_BOOK.learned[0], v->radio.dv.ur) != 0 ||
			strcmp(G_BOOK.learned[1], v->radio.dv.r1) != 0 || strcmp(G_BOOK.learned[2], v->radio.dv.r2) != 0)) {
		snprintf(G_BOOK.learned[0], sizeof(G_BOOK.learned[0]), "%s", v->radio.dv.ur);
		snprintf(G_BOOK.learned[1], sizeof(G_BOOK.learned[1]), "%s", v->radio.dv.r1);
		snprintf(G_BOOK.learned[2], sizeof(G_BOOK.learned[2]), "%s", v->radio.dv.r2);
		if (dv_book_learn(G_BOOK.book, v->radio.dv.ur, v->radio.dv.r1, v->radio.dv.r2))
			book_changed();
	}
	// Addition 79: the access repeater the rig sits on, with its frequency and shift
	hist_follow(v, on);	/* RX history: the window open or not */
	if (v->dv_acc_valid && G_BOOK.acc != NULL && dv_access_add(G_BOOK.acc, &v->dv_acc))
		book_changed();
	if (!G.open)
		return;
	if (G.seq_shown != G_BOOK.seq)
		fill_lists();

	// MY, UR / R1 / R2, the route they make
	snprintf(t, sizeof(t), "%s%s%s", on && v->radio.dv.my_valid ? v->radio.dv.my : "--------",
		on && v->radio.dv.my_valid && v->radio.dv.my_note[0] != '\0' ? " /" : "",
		on && v->radio.dv.my_valid ? v->radio.dv.my_note : "");
	if (strcmp(lv_label_get_text(G.my), t) != 0)
		lv_label_set_text(G.my, t);
	show_field(G.cell[0], v->radio.dv.ur, tx_known);
	show_field(G.cell[1], v->radio.dv.r1, tx_known);
	show_field(G.cell[2], v->radio.dv.r2, tx_known);
	if (tx_known)
		kind = dv_route_of(v->radio.dv.ur, v->radio.dv.r2, target);
	if (kind == DV_NONE)
		snprintf(t, sizeof(t), "%s", tx_known ? "-" : "");
	else if (kind == DV_LINK || kind == DV_REPEATER || kind == DV_CALL)
		snprintf(t, sizeof(t), "%s %s", dv_route_name(kind), target);
	else
		snprintf(t, sizeof(t), "%s", dv_route_name(kind));
	if (strcmp(lv_label_get_text(G.route), t) != 0)
		lv_label_set_text(G.route, t);
	snprintf(t, sizeof(t), "%s%s%s", tx_known && v->radio.dv.r1[0] != ' ' ? "via " : "",
		tx_known ? v->radio.dv.r1 : "", tx_known && kind != DV_LOCAL && v->radio.dv.r2[0] != ' ' ? " gateway" : "");
	if (strcmp(lv_label_get_text(G.via), t) != 0)
		lv_label_set_text(G.via, t);
	snprintf(t, sizeof(t), "%s", on && v->radio.dv.msg_valid ? v->radio.dv.msg : "");
	if (strcmp(lv_label_get_text(G.msg), t) != 0)
		lv_label_set_text(G.msg, t);

	// The key of the route in use lit, the keys usable with a repeater in R1
	for (size_t i = 0; i < C_N_KEYS; i++)
		ui_button_set_led(G.key[i], kind == C_KEYS[i].kind);
	for (size_t row = 0; row < C_N_ROWS; row++)
		ui_button_set_led(G.row_key[row], kind == C_ROWS[row].kind);
	set_usable(tx_known && link_has_command("DV TX Call") && dv_gateway_of(v->radio.dv.r1, gw));
	// USE: connected, the rig sets UR / R1 / R2, a repeater learned (no repeater in R1 needed)
	lv_obj_set_state(G.acc_key, LV_STATE_DISABLED,
		!(on && link_has_command("DV TX Call") && G_BOOK.acc != NULL && G_BOOK.acc->n > 0));

	snprintf(t, sizeof(t), "%s", !v->connected ? "not connected" : !on ? "" :
		!link_has_command("DV TX Call") ? "this rig has no D-STAR call signs" :
		!tx_known ? "reading ..." : !in_dv ? "MAIN not in DV (the rig keeps these for DV)" :
		!dv_gateway_of(v->radio.dv.r1, gw) ? "no repeater in R1: pick one on the rig" : "");
	if (strcmp(lv_label_get_text(G.note), t) != 0)
		lv_label_set_text(G.note, t);
	update_rx(v, on);
	hist_show();
}

void ui_dstar_my_locator(const char *loc)
{
	G_MY_LOC = loc;
}
