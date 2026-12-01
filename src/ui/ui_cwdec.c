// SPDX-License-Identifier: GPL-3.0-or-later
//
// The CW decoder window. See ui_cwdec.h.
//

#include "ui/ui_cwdec.h"

#include <stdio.h>
#include <string.h>

#include "app/controls.h"
#include "core/cw_decode.h"
#include "core/session.h"
#include "ui/ui_sdl.h"
#include "ui/ui_theme.h"
#include "ui/ui_widgets.h"

#define C_HEAD_H	34
#define C_PAD		8
#define C_TAP_CHUNK	2048
#define C_PITCH_DEF	600		/* Hz, until the rig's is known */

static struct {
	bool open;
	lv_display_t *disp;
	uint32_t win_id;
	lv_indev_t *mouse;
	lv_indev_t *kbd;
	lv_group_t *group;
	int32_t w;			/* the display's size (it scales, ui_sdl) */
	int32_t h;

	//
	// Widgets
	//
	lv_obj_t *btn_rx[2];		/* MAIN / SUB */
	lv_obj_t *wpm;
	lv_obj_t *pitch;
	lv_obj_t *level;		/* the tone level bar */
	lv_obj_t *note;			/* why nothing is decoded */
	lv_obj_t *btn_clear;
	lv_obj_t *text;

	//
	// Decoder
	//
	int rx;				/* 0 MAIN, 1 SUB */
	struct cw_decode dec;
	uint32_t rate;			/* the rate the decoder was set up for */
	uint32_t shown;			/* dec.count when the text was last shown */
	bool active_was;		/* decoding at the last pass (it restarts when it starts) */
} G;

static float G_BUF[C_TAP_CHUNK];

//
// Layout: the header across, the text below it as large as the window
//

static void layout(void)
{
	lv_obj_set_pos(G.text, C_PAD, C_HEAD_H + C_PAD);
	lv_obj_set_size(G.text, G.w - 2 * C_PAD, G.h - C_HEAD_H - 2 * C_PAD);
	lv_obj_set_x(G.btn_clear, G.w - 76 - C_PAD);
	lv_obj_set_x(G.note, G.w - 76 - C_PAD - 190);
}

static void cwdec_fit(lv_display_t *disp, int32_t w, int32_t h, void *user)
{
	(void)disp;
	(void)user;
	G.w = w;
	G.h = h;
	layout();
}

//
// Buttons
//

static void show_rx(void)
{
	for (int i = 0; i < 2; i++)
		ui_button_set_led(G.btn_rx[i], G.rx == i);
}

static void drain(void)
{
	struct session *s = link_session();

	if (s == NULL)
		return;
	while (session_rx_tap(s, G.rx, G_BUF, C_TAP_CHUNK) == C_TAP_CHUNK)
		;	/* what came before is not decoded */
}

static void on_rx(lv_event_t *e)
{
	const int rx = (int)(intptr_t)lv_event_get_user_data(e);

	if (rx == G.rx)
		return;
	G.rx = rx;
	show_rx();
	drain();
	cw_decode_reset(&G.dec);
	G.shown = 0;
	lv_label_set_text(G.text, "");
}

static void on_clear(lv_event_t *e)
{
	(void)e;
	cw_decode_clear_text(&G.dec);
	G.shown = G.dec.count;
	lv_label_set_text(G.text, "");
}

//
// Window
//

static void build(lv_obj_t *scr)
{
	lv_obj_t *t;

	G.btn_rx[0] = ui_button(scr, C_PAD, 6, 64, 22, "MAIN", true);
	G.btn_rx[1] = ui_button(scr, C_PAD + 70, 6, 64, 22, "SUB", true);
	for (int i = 0; i < 2; i++)
		ui_button_on_click(G.btn_rx[i], on_rx, (void *)(intptr_t)i);

	G.wpm = ui_text(scr, 160, 9, "-- WPM", UI_F_TEXT, UI_C_LCD_TEXT);
	G.pitch = ui_text(scr, 230, 9, "--- Hz", UI_F_TEXT, UI_C_LCD_DIM);
	t = ui_text(scr, 296, 9, "TONE", UI_F_SMALL, UI_C_LCD_DIM);
	(void)t;
	G.level = lv_bar_create(scr);
	lv_obj_set_pos(G.level, 326, 12);
	lv_obj_set_size(G.level, 60, 8);
	lv_bar_set_range(G.level, 0, 100);
	lv_obj_set_style_bg_color(G.level, lv_color_hex(UI_C_PANEL_BORDER), LV_PART_MAIN);
	lv_obj_set_style_bg_color(G.level, lv_color_hex(UI_C_LCD_RX), LV_PART_INDICATOR);
	lv_obj_set_style_radius(G.level, 2, LV_PART_MAIN);
	lv_obj_set_style_radius(G.level, 2, LV_PART_INDICATOR);
	G.note = ui_text(scr, 0, 9, "", UI_F_SMALL, UI_C_LCD_DIM);
	lv_obj_set_width(G.note, 186);
	lv_obj_set_style_text_align(G.note, LV_TEXT_ALIGN_RIGHT, 0);
	G.btn_clear = ui_button(scr, 0, 6, 76, 22, "CLEAR", false);
	ui_button_on_click(G.btn_clear, on_clear, NULL);

	G.text = lv_label_create(scr);
	lv_label_set_long_mode(G.text, LV_LABEL_LONG_WRAP);
	lv_obj_set_style_text_font(G.text, UI_F_TAG, 0);
	lv_obj_set_style_text_color(G.text, lv_color_hex(UI_C_LCD_TEXT), 0);
	lv_obj_set_style_bg_color(G.text, lv_color_hex(UI_C_PANEL_BG), 0);
	lv_obj_set_style_bg_opa(G.text, LV_OPA_COVER, 0);
	lv_obj_set_style_border_color(G.text, lv_color_hex(UI_C_PANEL_BORDER), 0);
	lv_obj_set_style_border_width(G.text, 1, 0);
	lv_obj_set_style_pad_all(G.text, 6, 0);
	lv_obj_set_style_text_line_space(G.text, 4, 0);
	lv_label_set_text(G.text, "");
	layout();
	show_rx();
}

bool ui_cwdec_open(void)
{
	SDL_Window *sw;
	lv_obj_t *scr;

	if (G.open)
		return true;
	memset(&G, 0, sizeof(G));
	G.disp = lv_sdl_window_create(UI_CWDEC_W, UI_CWDEC_H);
	if (G.disp == NULL)
		return false;
	G.open = true;
	G.w = UI_CWDEC_W;
	G.h = UI_CWDEC_H;
	lv_sdl_window_set_title(G.disp, "CW Decoder");
	ui_sdl_scalable(G.disp, UI_CWDEC_W, UI_CWDEC_H, cwdec_fit, NULL);
	sw = SDL_RenderGetWindow(lv_sdl_window_get_renderer(G.disp));
	G.win_id = sw != NULL ? SDL_GetWindowID(sw) : 0;
	ui_sdl_owned(sw);	/* above the main window */

	// Its own pointer and keyboard, as a scope window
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
	drain();
	return true;
}

void ui_cwdec_close(void)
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
	lv_display_delete(G.disp);	/* the SDL window and the screen go with it */
	memset(&G, 0, sizeof(G));
}

bool ui_cwdec_is_open(void)
{
	return G.open;
}

bool ui_cwdec_window(uint32_t sdl_window_id)
{
	return G.open && sdl_window_id != 0 && sdl_window_id == G.win_id;
}

bool ui_cwdec_position(int *x, int *y)
{
	SDL_Window *sw = G.open ? SDL_GetWindowFromID(G.win_id) : NULL;

	if (sw == NULL)
		return false;
	SDL_GetWindowPosition(sw, x, y);
	return true;
}

bool ui_cwdec_size(int *w, int *h)
{
	if (!G.open)
		return false;
	ui_sdl_get_size(G.disp, w, h);
	return *w > 0 && *h > 0;
}

void ui_cwdec_place(int x, int y, int w, int h)
{
	SDL_Window *sw = G.open ? SDL_GetWindowFromID(G.win_id) : NULL;

	if (sw == NULL)
		return;
	SDL_SetWindowPosition(sw, x, y);
	ui_sdl_set_size(G.disp, w, h);
}

//
// Decoding
//

// The receiver's mode is CW or CW-R (the rig's own pitch then gives the tone)
static bool in_cw(const struct radio_state *st, int rx)
{
	const struct radio_rx *r = &st->rx[link_rx_index(st, rx)];

	return r->mode[0].valid && strncmp(r->mode[0].name, "CW", 2) == 0;
}

void ui_cwdec_update(const struct link_view *v)
{
	struct session *s = link_session();
	const bool two = v->connected && v->radio.receivers > 1;
	const uint32_t rate = s != NULL && v->connected ? session_rx_tap_rate(s) : 0;
	const bool active = rate != 0 && in_cw(&v->radio, two ? G.rx : 0);
	int pitch = 0;
	char t[48];
	size_t n;

	if (!G.open)
		return;

	// One receiver: MAIN only
	lv_obj_update_flag(G.btn_rx[1], LV_OBJ_FLAG_HIDDEN, !two);
	if (!two && G.rx != 0) {
		G.rx = 0;
		show_rx();
	}

	if (rate != G.rate) {
		cw_decode_init(&G.dec, rate);
		G.rate = rate;
		G.shown = 0;
	}
	if (active && !G.active_was) {
		drain();
		cw_decode_reset(&G.dec);	/* from the start: the floor settles again */
		G.shown = 0;
	}
	G.active_was = active;

	if (!ctl_get(&v->radio, CTL_CW_PITCH, 0, &pitch) || pitch < 200 || pitch > 1200)
		pitch = C_PITCH_DEF;
	if (active) {
		while ((n = session_rx_tap(s, G.rx, G_BUF, C_TAP_CHUNK)) > 0)
			cw_decode_feed(&G.dec, G_BUF, n, pitch);
	} else if (s != NULL) {
		drain();
	}

	// The text when it changed, the speed, the level, why nothing comes
	if (G.dec.count != G.shown) {
		G.shown = G.dec.count;
		lv_label_set_text(G.text, cw_decode_text(&G.dec));
	}
	if (active) {
		snprintf(t, sizeof(t), "%d WPM", cw_decode_wpm(&G.dec));
		lv_label_set_text(G.wpm, t);
		snprintf(t, sizeof(t), "%d Hz", pitch);
		lv_label_set_text(G.pitch, t);
		lv_bar_set_value(G.level, (int32_t)(G.dec.key ? 100 : G.dec.level * 60.0f), LV_ANIM_OFF);
	} else {
		lv_label_set_text(G.wpm, "-- WPM");
		lv_label_set_text(G.pitch, "--- Hz");
		lv_bar_set_value(G.level, 0, LV_ANIM_OFF);
	}
	lv_label_set_text(G.note, !v->connected ? "not connected" : rate == 0 ? "no RX audio" :
		!active ? (G.rx == 0 ? "MAIN not in CW" : "SUB not in CW") : "");
}
