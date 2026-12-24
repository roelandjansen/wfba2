// SPDX-License-Identifier: GPL-3.0-or-later
//
// The FreeDV window. See ui_fdv.h.
//

#include "ui/ui_fdv.h"

#include <stdio.h>
#include <string.h>

#include "app/fdv.h"
#include "ui/ui_sdl.h"
#include "ui/ui_theme.h"
#include "ui/ui_widgets.h"

#define C_PAD		8
#define C_GREEN		0x4caf50

// The choice, kept while the window comes and goes: MAIN, RADE V2 (FreeDV's current mode)
static struct {
	int rx;
	bool v2;
} G_SEL = { 0, true };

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
	lv_obj_t *tune;			/* V2: tune lower / higher */
	lv_obj_t *eoo;
	lv_obj_t *call;			/* DE and the call sign decoded (2026-12-24) */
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
}

static void on_mode(lv_event_t *e)
{
	G_SEL.v2 = (intptr_t)lv_event_get_user_data(e) == 1;
	restart_if_running();
}

// TX RADE: TRANSMIT in the main window sends RADE while this is lit (not kept between runs)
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

static void on_on(lv_event_t *e)
{
	struct fdv_status st;

	(void)e;
	fdv_get(&st);
	if (st.running)
		fdv_stop();
	else
		fdv_start(G_SEL.rx, G_SEL.v2);
	show_choice();
}

//
// Window
//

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
	G.sync = ui_text(scr, C_PAD, 48, "SYNC", UI_F_TEXT, UI_C_LCD_DIM);
	G.snr = ui_text(scr, C_PAD + 60, 48, "SNR --", UI_F_TEXT, UI_C_LCD_DIM);
	lv_obj_set_width(G.snr, 96);
	G.foff = ui_text(scr, C_PAD + 160, 48, "", UI_F_TEXT, UI_C_LCD_DIM);
	lv_obj_set_width(G.foff, 120);
	G.tune = ui_text(scr, C_PAD + 284, 48, "", UI_F_TEXT, 0xffb000);
	lv_obj_set_width(G.tune, 110);
	G.eoo = ui_text(scr, UI_FDV_W - C_PAD - 100, 48, "", UI_F_TEXT, UI_C_LCD_DIM);
	lv_obj_set_width(G.eoo, 100);
	lv_obj_set_style_text_align(G.eoo, LV_TEXT_ALIGN_RIGHT, 0);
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
	G.note = ui_text(scr, C_PAD, 114, "", UI_F_SMALL, UI_C_LCD_DIM);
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

	if (!G.open)
		return;
	fdv_get(&st);
	ui_button_set_led(G.btn_on, st.running);
	lv_obj_set_style_text_color(G.sync, lv_color_hex(st.running && st.sync ? C_GREEN : UI_C_LCD_DIM), 0);
	if (st.running && st.sync) {
		snprintf(t, sizeof(t), "SNR %.0f dB", (double)st.snr_db);
		set_text(G.snr, t);
		snprintf(t, sizeof(t), "OFFSET %+.1f Hz", (double)st.foff_hz);
		set_text(G.foff, t);
	} else {
		set_text(G.snr, "SNR --");
		set_text(G.foff, "");
	}
	set_text(G.tune, !st.running || st.mistune == 0 ? "" : st.mistune > 0 ? "TUNE HIGHER" : "TUNE LOWER");
	if (st.running && st.eoo > 0)
		snprintf(t, sizeof(t), "END OF OVER %u", (unsigned int)st.eoo);
	else
		t[0] = '\0';
	set_text(G.eoo, t);
	// The call sign of the over (FreeDV reliable text), kept until the next one or a restart
	if (st.running && st.callsign[0] != '\0')
		snprintf(t, sizeof(t), "DE %s", st.callsign);
	else
		t[0] = '\0';
	set_text(G.call, t);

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
		snprintf(t, sizeof(t), "RECEIVE: RADE %s on %s, the speech in place of its audio (USB, a 3 kHz filter)",
			G_SEL.v2 ? "V2" : "V1", G_SEL.rx == 0 ? "MAIN" : "SUB");
	else if (!v->connected)
		snprintf(t, sizeof(t), "not connected");
	else if (!st.sync)
		snprintf(t, sizeof(t), "RADE %s on %s: listening, no sync", st.v2 ? "V2" : "V1", st.rx == 0 ? "MAIN" : "SUB");
	else
		snprintf(t, sizeof(t), "RADE %s on %s: decoding, %u frames", st.v2 ? "V2" : "V1", st.rx == 0 ? "MAIN" : "SUB",
			(unsigned int)st.frames);
	set_text(G.note, t);
}
