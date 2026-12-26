// SPDX-License-Identifier: GPL-3.0-or-later
//
// The FreeDV window. See ui_fdv.h.
//

#include "ui/ui_fdv.h"

#include <stdio.h>
#include <string.h>

#include "core/dv.h"
#include "core/fdv.h"
#include "core/fdv_reporter.h"
#include "core/fdv_rig.h"
#include "ui/ui_sdl.h"
#include "ui/ui_theme.h"
#include "ui/ui_widgets.h"

#define C_PAD		8
#define C_GREEN		0x4caf50

// The choice, kept while the window comes and goes: MAIN, RADE V2 (FreeDV's current mode)
static struct {
	int rx;
	bool v2;
	bool keep;		/* REMEMBER FOR THIS RIG */
} G_SEL = { 0, true, false };

// The station's locator (prefs my_locator), edited by GRID in place
static char *G_LOC;
static size_t G_LOC_N;

static struct {
	bool open;
	lv_display_t *disp;
	uint32_t win_id;
	lv_indev_t *mouse;
	lv_indev_t *kbd;
	lv_group_t *group;

	//
	// Widgets
	//
	lv_obj_t *btn_rx[2];		/* MAIN / SUB */
	lv_obj_t *btn_mode[2];		/* V1 / V2 */
	lv_obj_t *btn_on;
	lv_obj_t *btn_tx;		/* TX RADE: TRANSMIT sends RADE (2026-12-24) */
	lv_obj_t *my_call;		/* MY CALL: the call sign transmit sends */
	lv_obj_t *sync;			/* SYNC: green in sync */
	lv_obj_t *snr;
	lv_obj_t *foff;
	lv_obj_t *level;		/* the audio level (2026-12-25) */
	lv_obj_t *tune;			/* V2: tune lower / higher */
	lv_obj_t *eoo;
	lv_obj_t *call;			/* DE and the call sign decoded (2026-12-24) */
	lv_obj_t *btn_rep;		/* REPORTER: FreeDV Reporter on (2026-12-24) */
	lv_obj_t *keep;			/* REMEMBER FOR THIS RIG (2026-12-25) */
	lv_obj_t *usbd;			/* USB-D 1.2k (2026-12-26): RECEIVE with V2 sets the rig so */
	lv_obj_t *grid;			/* GRID: the station's locator */
	lv_obj_t *rep;			/* the reporter's state */
	lv_obj_t *note;
} G;

//
// Buttons
//

static void show_choice(void)
{
	struct fdv_status st;

	fdv_get(&st);
	for (int i = 0; i < 2; i++) {
		ui_button_set_led(G.btn_rx[i], G_SEL.rx == i);
		ui_button_set_led(G.btn_mode[i], G_SEL.v2 == (i == 1));
	}
	ui_button_set_led(G.btn_on, st.running);
}

// A change while running: receive again with it
static void restart_if_running(void)
{
	struct fdv_status st;

	fdv_get(&st);
	if (st.running)
		fdv_start(G_SEL.rx, G_SEL.v2);
	show_choice();
}

static void on_rx(lv_event_t *e)
{
	G_SEL.rx = (int)(intptr_t)lv_event_get_user_data(e);
	restart_if_running();
	fdv_rig_press();
}

static void on_mode(lv_event_t *e)
{
	G_SEL.v2 = (intptr_t)lv_event_get_user_data(e) == 1;
	restart_if_running();
	fdv_rig_press();
}

// TX RADE: TRANSMIT in the main window sends RADE while this is lit (kept between runs only
// with REMEMBER FOR THIS RIG)
static void on_tx(lv_event_t *e)
{
	(void)e;
	fdv_tx_arm(!fdv_tx_armed());
	ui_button_set_led(G.btn_tx, fdv_tx_armed());
}

// MY CALL taken (Enter or leaving the field): kept, as sent (upper case, no spaces)
static void on_my_call(lv_event_t *e)
{
	(void)e;
	fdv_set_callsign(lv_textarea_get_text(G.my_call));
	if (strcmp(lv_textarea_get_text(G.my_call), fdv_callsign()) != 0)
		lv_textarea_set_text(G.my_call, fdv_callsign());
}

// REMEMBER FOR THIS RIG: V1 / V2, MAIN / SUB, RECEIVE and TX RADE as they are left (REPORTER,
// MY CALL and GRID are kept anyway)
static void on_keep(lv_event_t *e)
{
	(void)e;
	G_SEL.keep = lv_obj_has_state(G.keep, LV_STATE_CHECKED);
}

// USB-D 1.2k: RECEIVE with V2 sets the receiver to USB-D, FIL2 and the 1.2 kHz roofing filter
// where there is one, and puts it back (core/fdv_rig.h). Kept with REMEMBER FOR THIS RIG
static void on_usbd(lv_event_t *e)
{
	(void)e;
	fdv_rig_enable(lv_obj_has_state(G.usbd, LV_STATE_CHECKED));
	fdv_rig_press();
}

void ui_fdv_store(struct conn_fdv *p)
{
	struct fdv_status st;

	fdv_get(&st);
	memset(p, 0, sizeof(*p));
	if (!G_SEL.keep)
		return;
	p->keep = true;
	p->v1 = !G_SEL.v2;
	p->sub = G_SEL.rx == 1;
	p->receive = st.running;
	p->tx = st.tx_armed;
	p->usbd = fdv_rig_enabled();
}

void ui_fdv_restore(const struct conn_fdv *p)
{
	// Another connection's (2026-12-26): all of it as that one was left, or off
	G_SEL.keep = p->keep;
	G_SEL.v2 = !p->v1;
	G_SEL.rx = p->sub ? 1 : 0;
	fdv_rig_enable(p->usbd);
	if (fdv_available()) {
		fdv_tx_arm(false);
		fdv_stop();
		if (p->receive)
			fdv_start(G_SEL.rx, G_SEL.v2);
		fdv_tx_arm(p->tx);
	}
	if (G.open) {
		lv_obj_set_state(G.keep, LV_STATE_CHECKED, G_SEL.keep);
		lv_obj_set_state(G.usbd, LV_STATE_CHECKED, fdv_rig_enabled());
		show_choice();
	}
}

// REPORTER: on qso.freedv.org while RECEIVE runs (kept)
static void on_rep(lv_event_t *e)
{
	(void)e;
	fdvr_set_enabled(!fdvr_enabled());
	ui_button_set_led(G.btn_rep, fdvr_enabled());
}

// GRID: the locator as it is written (JO22ma), 4 to 8 (prefs my_locator: the D-STAR
// distances use it too)
static void on_grid(lv_event_t *e)
{
	const char *t = lv_textarea_get_text(G.grid);
	char loc[9];

	(void)e;
	dv_locator_text(t, loc, sizeof(loc));
	if (G_LOC != NULL && G_LOC_N > 0)
		snprintf(G_LOC, G_LOC_N, "%s", loc);
	fdvr_set_grid(G_LOC != NULL ? G_LOC : loc);
	if (G_LOC != NULL && strcmp(t, G_LOC) != 0)
		lv_textarea_set_text(G.grid, G_LOC);
}

void ui_fdv_my_locator(char *loc, size_t n)
{
	G_LOC = loc;
	G_LOC_N = n;
	if (loc != NULL)
		dv_locator_text(loc, loc, n);	/* JO22MA of before 2026-12-26 */
}

static void on_on(lv_event_t *e)
{
	struct fdv_status st;

	(void)e;
	fdv_get(&st);
	if (st.running)
		fdv_stop();
	else {
		fdv_start(G_SEL.rx, G_SEL.v2);
		fdv_rig_press();
	}
	show_choice();
}

//
// Window
//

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

static void build(lv_obj_t *scr)
{
	const bool have = fdv_available();

	G.btn_rx[0] = ui_button(scr, C_PAD, 8, 64, 24, "MAIN", true);
	G.btn_rx[1] = ui_button(scr, C_PAD + 70, 8, 64, 24, "SUB", true);
	G.btn_mode[0] = ui_button(scr, C_PAD + 156, 8, 64, 24, "V1", true);
	G.btn_mode[1] = ui_button(scr, C_PAD + 226, 8, 64, 24, "V2", true);
	G.btn_on = ui_button(scr, UI_FDV_W - C_PAD - 96, 8, 96, 24, "RECEIVE", true);
	for (int i = 0; i < 2; i++) {
		ui_button_on_click(G.btn_rx[i], on_rx, (void *)(intptr_t)i);
		ui_button_on_click(G.btn_mode[i], on_mode, (void *)(intptr_t)i);
	}
	ui_button_on_click(G.btn_on, on_on, NULL);
	G.btn_tx = ui_button(scr, C_PAD + 304, 8, 96, 24, "TX RADE", true);
	ui_button_on_click(G.btn_tx, on_tx, NULL);
	ui_button_set_led(G.btn_tx, fdv_tx_armed());
	if (!have)
		lv_obj_add_state(G.btn_tx, LV_STATE_DISABLED);
	if (!have)
		lv_obj_add_state(G.btn_on, LV_STATE_DISABLED);

	// Status: fixed places and widths, nothing moves as the values change
	// (monospace, 7.2 px a character; the texts always as wide as their longest)
	G.sync = ui_text(scr, C_PAD, 48, "SYNC", UI_F_CALL_TEXT, UI_C_LCD_DIM);
	G.snr = ui_text(scr, C_PAD + 42, 48, "", UI_F_CALL_TEXT, UI_C_LCD_DIM);
	G.foff = ui_text(scr, C_PAD + 127, 48, "", UI_F_CALL_TEXT, UI_C_LCD_DIM);
	G.level = ui_text(scr, C_PAD + 248, 48, "", UI_F_CALL_TEXT, UI_C_LCD_DIM);
	G.tune = ui_text(scr, C_PAD + 347, 48, "", UI_F_CALL_TEXT, 0xffb000);
	G.eoo = ui_text(scr, C_PAD + 436, 48, "", UI_F_CALL_TEXT, UI_C_LCD_DIM);
	G.call = ui_text(scr, C_PAD, 74, "", UI_F_CALL_MODE, UI_C_LCD_TEXT);
	lv_obj_set_width(G.call, 280);
	ui_text(scr, C_PAD + 300, 80, "MY CALL", UI_F_SMALL, UI_C_LCD_DIM);
	G.my_call = lv_textarea_create(scr);
	lv_obj_set_pos(G.my_call, C_PAD + 360, 72);
	lv_obj_set_size(G.my_call, UI_FDV_W - 2 * C_PAD - 360, 30);
	lv_textarea_set_one_line(G.my_call, true);
	lv_textarea_set_max_length(G.my_call, 15);
	lv_obj_set_style_text_font(G.my_call, UI_F_TEXT, 0);
	lv_obj_set_style_pad_ver(G.my_call, 4, 0);
	lv_textarea_set_placeholder_text(G.my_call, "PA0ABC");
	lv_textarea_set_text(G.my_call, fdv_callsign());
	lv_obj_add_event_cb(G.my_call, on_my_call, LV_EVENT_READY, NULL);
	lv_obj_add_event_cb(G.my_call, on_my_call, LV_EVENT_DEFOCUSED, NULL);
	if (G.group != NULL)
		lv_group_add_obj(G.group, G.my_call);	/* typed into */
	// FreeDV Reporter (2026-12-24): REPORTER, GRID, and its state
	G.btn_rep = ui_button(scr, C_PAD, 114, 96, 24, "REPORTER", true);
	lv_obj_add_event_cb(G.btn_rep, on_rep, LV_EVENT_CLICKED, NULL);
	ui_button_set_led(G.btn_rep, fdvr_enabled());
	if (!have)
		lv_obj_add_state(G.btn_rep, LV_STATE_DISABLED);
	G.keep = check(scr, C_PAD + 112, 104, "REMEMBER FOR THIS RIG", G_SEL.keep, on_keep);
	G.usbd = check(scr, C_PAD + 112, 126, "USB-D 1.2k (V2)", fdv_rig_enabled(), on_usbd);
	if (!have)
		lv_obj_add_state(G.usbd, LV_STATE_DISABLED);
	ui_text(scr, C_PAD + 300, 120, "GRID", UI_F_SMALL, UI_C_LCD_DIM);
	G.grid = lv_textarea_create(scr);
	lv_obj_set_pos(G.grid, C_PAD + 360, 112);
	lv_obj_set_size(G.grid, UI_FDV_W - 2 * C_PAD - 360, 30);
	lv_textarea_set_one_line(G.grid, true);
	lv_textarea_set_max_length(G.grid, 8);
	lv_obj_set_style_text_font(G.grid, UI_F_TEXT, 0);
	lv_obj_set_style_pad_ver(G.grid, 4, 0);
	lv_textarea_set_placeholder_text(G.grid, "JO22");
	lv_textarea_set_text(G.grid, G_LOC != NULL ? G_LOC : "");
	lv_obj_add_event_cb(G.grid, on_grid, LV_EVENT_READY, NULL);
	lv_obj_add_event_cb(G.grid, on_grid, LV_EVENT_DEFOCUSED, NULL);
	if (G.group != NULL)
		lv_group_add_obj(G.group, G.grid);
	G.rep = ui_text(scr, C_PAD, 150, "", UI_F_SMALL, UI_C_LCD_DIM);
	lv_obj_set_width(G.rep, UI_FDV_W - 2 * C_PAD);
	lv_label_set_long_mode(G.rep, LV_LABEL_LONG_CLIP);
	G.note = ui_text(scr, C_PAD, 166, "", UI_F_SMALL, UI_C_LCD_DIM);
	lv_obj_set_width(G.note, UI_FDV_W - 2 * C_PAD);
	lv_label_set_long_mode(G.note, LV_LABEL_LONG_CLIP);
	show_choice();
}

static void fdv_fit(lv_display_t *disp, int32_t w, int32_t h, void *user)
{
	(void)disp;
	(void)w;
	(void)h;
	(void)user;
}

bool ui_fdv_open(void)
{
	SDL_Window *sw;
	lv_obj_t *scr;

	if (G.open)
		return true;
	memset(&G, 0, sizeof(G));
	G.disp = lv_sdl_window_create(UI_FDV_W, UI_FDV_H);
	if (G.disp == NULL)
		return false;
	G.open = true;
	lv_sdl_window_set_title(G.disp, "FreeDV");
	ui_sdl_scalable(G.disp, UI_FDV_W, UI_FDV_H, fdv_fit, NULL);
	sw = SDL_RenderGetWindow(lv_sdl_window_get_renderer(G.disp));
	G.win_id = sw != NULL ? SDL_GetWindowID(sw) : 0;
	ui_sdl_owned(sw);	/* above the main window */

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
	lv_obj_set_style_bg_color(scr, lv_color_hex(UI_C_LCD_BG), 0);
	lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
	lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
	build(scr);
	return true;
}

// Closing the window leaves the receiver as it is: decoding goes on without it
void ui_fdv_close(void)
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

bool ui_fdv_is_open(void)
{
	return G.open;
}

bool ui_fdv_window(uint32_t sdl_window_id)
{
	return G.open && sdl_window_id != 0 && sdl_window_id == G.win_id;
}

bool ui_fdv_position(int *x, int *y)
{
	SDL_Window *sw = G.open ? SDL_GetWindowFromID(G.win_id) : NULL;

	if (sw == NULL)
		return false;
	SDL_GetWindowPosition(sw, x, y);
	return true;
}

bool ui_fdv_size(int *w, int *h)
{
	if (!G.open)
		return false;
	ui_sdl_get_size(G.disp, w, h);
	return *w > 0 && *h > 0;
}

void ui_fdv_place(int x, int y, int w, int h)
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

void ui_fdv_update(const struct link_view *v)
{
	struct fdv_status st;
	char t[96];
	char warn[48];
	const char *mode = "";
	bool wrong;
	bool busy = false;	/* not in sync and something to do: tune, silence */
	char rig[64];		/* USB-D 1.2k: what the rig is set to, or a warning */
	bool rig_warn;
	bool in_sync;

	if (!G.open)
		return;
	fdv_get(&st);
	// The receiver's mode (2026-12-25): in the line below, a warning in amber in its place
	// when it is wrong for RADE (V2 off USB, anything but USB / LSB)
	if (v->connected) {
		const int i = link_rx_index(&v->radio, st.rx);

		if (i >= 0 && i < RADIO_MAX_RX && v->radio.rx[i].mode[0].valid)
			mode = v->radio.rx[i].mode[0].name;
	}
	wrong = fdv_mode_warning(st.v2, mode, warn, sizeof(warn));
	rig_warn = fdv_rig_text(rig, sizeof(rig));
	if (rig[0] != '\0' && !rig_warn)
		mode = rig;
	ui_button_set_led(G.btn_on, st.running);
	lv_obj_set_style_text_color(G.sync, lv_color_hex(st.running && st.sync && st.audio ? C_GREEN : UI_C_LCD_DIM), 0);
	// The row under the buttons: monospace, each value in its own columns, so nothing moves
	// (2026-12-25). OFFSET in sync, MATCH (how near the detector is to sync) while searching
	in_sync = st.running && st.sync && st.audio;
	if (in_sync)
		snprintf(t, sizeof(t), "SNR %3.0f dB", (double)st.snr_db);
	else
		snprintf(t, sizeof(t), "SNR  -- dB");
	set_text(G.snr, t);
	if (in_sync)
		snprintf(t, sizeof(t), "OFFSET %+5.1f Hz", (double)st.foff_hz);
	else if (st.running && !st.tx && st.audio && st.match >= 0)
		snprintf(t, sizeof(t), "MATCH  %3d %%", st.match);
	else
		snprintf(t, sizeof(t), "MATCH   -- %%");
	set_text(G.foff, t);
	if (st.running && !st.tx && st.audio)
		snprintf(t, sizeof(t), "AUDIO %3.0f dB", (double)(st.level_db < -99.0f ? -99.0f : st.level_db));
	else
		snprintf(t, sizeof(t), "AUDIO  -- dB");
	set_text(G.level, t);
	set_text(G.tune, !st.running || st.mistune == 0 ? "" : st.mistune > 0 ? "TUNE HIGHER" : "TUNE LOWER");
	if (st.running && st.eoo > 0)
		snprintf(t, sizeof(t), "OVERS %3u", (unsigned int)st.eoo);
	else
		t[0] = '\0';
	set_text(G.eoo, t);
	// The call sign of the over (FreeDV reliable text), kept until the next one or a restart
	if (st.running && st.callsign[0] != '\0')
		snprintf(t, sizeof(t), "DE %s", st.callsign);
	else
		t[0] = '\0';
	set_text(G.call, t);

	// FreeDV Reporter: cyan while on qso.freedv.org, amber while it fails or connects
	{
		struct fdvr_status rs;

		fdvr_get(&rs);
		ui_button_set_led(G.btn_rep, rs.state != FDVR_OFF);
		set_text(G.rep, rs.note);
		lv_obj_set_style_text_color(G.rep, lv_color_hex(rs.state == FDVR_ON ? UI_C_TOOL_ACTIVE :
			rs.state == FDVR_FAILED || rs.state == FDVR_CONNECTING ? 0xffb020 : UI_C_LCD_DIM), 0);
	}

	ui_button_set_led(G.btn_tx, st.tx_armed);
	lv_obj_set_style_text_color(G.btn_tx, lv_color_hex(st.tx ? 0xff5252 : UI_C_BTN_TEXT), 0);	/* red on air */
	if (!fdv_available() || st.note[0] != '\0')
		snprintf(t, sizeof(t), "%s", st.note[0] != '\0' ? st.note : "built without RADE");
	else if (st.tx)
		snprintf(t, sizeof(t), "TRANSMITTING RADE %s%s%s", st.v2 ? "V2" : "V1", fdv_callsign()[0] != '\0' ? " as " : "",
			fdv_callsign());
	else if (st.note_tx[0] != '\0' && st.tx_armed)
		snprintf(t, sizeof(t), "TX RADE: %s", st.note_tx);
	else if (st.tx_armed && fdv_callsign()[0] == '\0')
		snprintf(t, sizeof(t), "TX RADE armed: TRANSMIT sends RADE (no call sign: MY CALL)");
	else if (st.tx_armed && !st.running)
		snprintf(t, sizeof(t), "TX RADE armed: RECEIVE first, transmit uses its RADE");
	else if (!st.running)
		snprintf(t, sizeof(t), "RECEIVE: RADE %s on %s, the speech in place of its audio (%s)",
			G_SEL.v2 ? "V2" : "V1", G_SEL.rx == 0 ? "MAIN" : "SUB",
			G_SEL.v2 && fdv_rig_enabled() ? "sets the rig to USB-D FIL2" : "USB, a 3 kHz filter");
	else if (!v->connected)
		snprintf(t, sizeof(t), "not connected");
	else if (wrong)
		snprintf(t, sizeof(t), "RADE %s on %s: %s", st.v2 ? "V2" : "V1", st.rx == 0 ? "MAIN" : "SUB", warn);
	else if (rig_warn)
		snprintf(t, sizeof(t), "RADE V2 on %s: %s", st.rx == 0 ? "MAIN" : "SUB", rig);
	else if (!in_sync) {
		const enum fdv_search s = fdv_search_state(&st);

		busy = s != FDV_SEARCHING;
		snprintf(t, sizeof(t), "RADE %s on %s %s: %s", st.v2 ? "V2" : "V1", st.rx == 0 ? "MAIN" : "SUB", mode,
			s == FDV_NO_AUDIO ? "no audio from the rig" : s == FDV_SILENCE ? "the audio is silent (squelch?)" :
			s == FDV_TUNE_HIGHER ? "a signal, too far off: tune higher" :
			s == FDV_TUNE_LOWER ? "a signal, too far off: tune lower" :
			st.v2 && mode != rig ? "searching (MATCH: noise gives 35-60, sync takes 100)" : "searching");
	}
	else
		snprintf(t, sizeof(t), "RADE %s on %s %s: decoding", st.v2 ? "V2" : "V1", st.rx == 0 ? "MAIN" : "SUB",
			mode);
	set_text(G.note, t);
	lv_obj_set_style_text_color(G.note, lv_color_hex(st.running && (wrong || busy || rig_warn) && v->connected ? 0xffb020 : UI_C_LCD_DIM), 0);
}
