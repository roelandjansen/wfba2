// SPDX-License-Identifier: GPL-3.0-or-later
//
// The D-STAR window. See ui_dstar.h.
//

#include "ui/ui_dstar.h"

#include <stdio.h>
#include <string.h>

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
#define C_CELL_FONT	UI_F_MODE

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
	enum dstar_list list;
} C_ROWS[] = {
	{ "REFLECTOR", "LINK", "REF030 C", DV_LINK, DSTAR_REF },
	{ "REPEATER", "ROUTE", "PI1ALK B", DV_REPEATER, DSTAR_RPT },
	{ "CALL", "CALL", "PA3XYZ", DV_CALL, DSTAR_CALL },
};
#define C_N_ROWS	(sizeof(C_ROWS) / sizeof(C_ROWS[0]))

// The book: kept apart from the window, which comes and goes
static struct {
	struct dstar_book *book;
	void (*changed)(void);
	uint32_t seq;			/* changes with the book */
	char learned[3][DV_FIELD + 1];	/* UR / R1 / R2 last learned from */
} G_BOOK;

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
	lv_obj_t *status;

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
		if (dstar_add(G_BOOK.book, C_ROWS[row].list, f))
			book_changed();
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
	char opts[DSTAR_BOOK_N * (DV_FIELD + 1) + 4];

	if (G_BOOK.book == NULL)
		return;
	for (size_t row = 0; row < C_N_ROWS; row++) {
		const enum dstar_list l = C_ROWS[row].list;
		size_t n = 0;

		opts[0] = '\0';
		for (int i = 0; i < G_BOOK.book->n[l]; i++)
			n += (size_t)snprintf(opts + n, sizeof(opts) - n, "%s%s", i > 0 ? "\n" : "",
				G_BOOK.book->e[l][i]);
		lv_dropdown_set_options(G.dd[row], opts[0] != '\0' ? opts : "-");
	}
	G.seq_shown = G_BOOK.seq;
}

static void build(lv_obj_t *scr)
{
	lv_obj_t *lcd;
	const int32_t cw = ui_digits_width(C_CELL_FONT, "W");
	static const char *const C_TAGS[3] = { "UR", "R1", "R2" };

	ui_text(scr, C_PAD, 8, "MY", UI_F_TEXT, UI_C_LCD_DIM);
	G.my = ui_text(scr, C_PAD + 26, 6, "--------", UI_F_TAG, UI_C_LCD_TEXT);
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
	G.route = ui_text(lcd, 270, 10, "", UI_F_MODE, C_AMBER);
	G.via = ui_text(lcd, 272, 40, "", UI_F_TEXT, UI_C_LCD_DIM);
	G.msg = ui_text(lcd, 272, 78, "", UI_F_TEXT, UI_C_LCD_TEXT);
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
		lv_obj_set_style_text_font(G.ta[row], UI_F_BUTTON, 0);
		lv_obj_set_style_pad_ver(G.ta[row], 5, 0);
		lv_obj_add_event_cb(G.ta[row], on_field_focus, LV_EVENT_CLICKED, NULL);
		if (G.group != NULL)
			lv_group_add_obj(G.group, G.ta[row]);

		G.dd[row] = lv_dropdown_create(scr);
		lv_obj_set_pos(G.dd[row], 220, y);
		lv_obj_set_size(G.dd[row], 200, 30);
		lv_obj_set_style_text_font(G.dd[row], UI_F_BUTTON, 0);
		lv_obj_set_style_pad_ver(G.dd[row], 5, 0);
		lv_dropdown_set_text(G.dd[row], "used before");
		lv_obj_add_event_cb(G.dd[row], on_pick, LV_EVENT_VALUE_CHANGED, (void *)(uintptr_t)row);

		G.row_key[row] = ui_button(scr, 430, y + 3, 122, 24, C_ROWS[row].key, true);
		ui_button_on_click(G.row_key[row], on_row_key, (void *)(uintptr_t)row);
	}

	G.status = ui_text(scr, C_PAD, C_ROW_Y + 3 * C_ROW_STEP + 4, "", UI_F_TEXT, UI_C_LCD_DIM);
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

void ui_dstar_book(struct dstar_book *book, void (*changed)(void))
{
	G_BOOK.book = book;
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
		if (dstar_learn(G_BOOK.book, v->radio.dv.ur, v->radio.dv.r1, v->radio.dv.r2))
			book_changed();
	}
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

	snprintf(t, sizeof(t), "%s", !v->connected ? "not connected" : !on ? "" :
		!link_has_command("DV TX Call") ? "this rig has no D-STAR call signs" :
		!tx_known ? "reading ..." : !in_dv ? "MAIN not in DV (the rig keeps these for DV)" :
		!dv_gateway_of(v->radio.dv.r1, gw) ? "no repeater in R1: pick one on the rig" : "");
	if (strcmp(lv_label_get_text(G.note), t) != 0)
		lv_label_set_text(G.note, t);
}
