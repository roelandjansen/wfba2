// SPDX-License-Identifier: GPL-3.0-or-later
//
// The main window, laid out as RS-BA1 v2. Coordinates follow the RS-BA1
// screenshot (IC-7610): menu 0-20, toolbar 20-90, body 90-740, status 740-760.
//

#include "ui/ui_main.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "ui/ui_theme.h"
#include "ui/ui_widgets.h"

#define C_MENU_H	20
#define C_TOOLBAR_Y	20
#define C_TOOLBAR_H	70
#define C_BODY_Y	90
#define C_BODY_H	650
#define C_STATUS_Y	740
#define C_STATUS_H	20

#define C_LCD_X		100
#define C_LCD_Y		2
#define C_LCD_W		664
#define C_LCD_H		366
#define C_SUB_X		340		/* SUB half of the LCD */

#define C_METER_TICKS	60

struct rx_lcd {
	lv_obj_t *freq;
	lv_obj_t *mode;
	lv_obj_t *filter;
	lv_obj_t *step;
	lv_obj_t *tags[12];	/* the indicator tags, dimmed while disconnected */
	size_t ntags;
};

struct ui_main {
	const struct ui_main_events *ev;

	//
	// Toolbar
	//
	lv_obj_t *tool_connect_tile;
	lv_obj_t *tool_connect_text;

	//
	// LCD
	//
	lv_obj_t *lcd;
	lv_obj_t *model;
	struct rx_lcd rx[2];
	lv_obj_t *tx_lamp;
	lv_obj_t *rx_lamp;

	//
	// Status bar
	//
	lv_obj_t *status;
};

static struct ui_main G_UI;

//
// Event glue
//

static void on_connect(lv_event_t *e)
{
	(void)e;
	if (G_UI.ev != NULL && G_UI.ev->connect_toggle != NULL)
		G_UI.ev->connect_toggle();
}

static void on_connect_set(lv_event_t *e)
{
	(void)e;
	if (G_UI.ev != NULL && G_UI.ev->connect_set != NULL)
		G_UI.ev->connect_set();
}

static void on_quit(lv_event_t *e)
{
	(void)e;
	if (G_UI.ev != NULL && G_UI.ev->quit != NULL)
		G_UI.ev->quit();
}

//
// Menu bar (File / View / Option / Help); only File > Exit works for now
//

static void build_menu(lv_obj_t *scr)
{
	static const char *const C_ITEMS[] = { "File", "View", "Option", "Help" };
	lv_obj_t *bar = ui_box(scr, 0, 0, UI_MAIN_W, C_MENU_H, UI_C_MENU_BG);
	int32_t x = 6;

	for (size_t i = 0; i < sizeof(C_ITEMS) / sizeof(C_ITEMS[0]); i++) {
		lv_obj_t *t = ui_text(bar, x, 3, C_ITEMS[i], UI_F_TEXT, UI_C_MENU_TEXT);

		lv_obj_add_flag(t, LV_OBJ_FLAG_CLICKABLE);
		x += (int32_t)strlen(C_ITEMS[i]) * 8 + 18;
	}
}

//
// Toolbar: icon tile with a caption, as the RS-BA1 toolbar
//

static lv_obj_t *tool(lv_obj_t *bar, int32_t x, const char *symbol, const char *caption, lv_event_cb_t cb,
		lv_obj_t **caption_out)
{
	lv_obj_t *tile = ui_box(bar, x + 10, 4, 50, 44, UI_C_TOOL_TILE);
	lv_obj_t *icon;
	lv_obj_t *cap;

	lv_obj_set_style_radius(tile, 4, 0);
	lv_obj_set_style_bg_grad_color(tile, lv_color_hex(UI_C_TOOL_TILE2), 0);
	lv_obj_set_style_bg_grad_dir(tile, LV_GRAD_DIR_VER, 0);
	lv_obj_set_style_border_width(tile, 1, 0);
	lv_obj_set_style_border_color(tile, lv_color_hex(0x5a5a5a), 0);
	lv_obj_add_flag(tile, LV_OBJ_FLAG_CLICKABLE);
	if (cb != NULL)
		lv_obj_add_event_cb(tile, cb, LV_EVENT_CLICKED, NULL);

	icon = ui_text(tile, 0, 0, symbol, UI_F_SUBFREQ, UI_C_TOOL_TEXT);
	lv_obj_center(icon);

	cap = ui_text(bar, x - 5, 50, caption, UI_F_TEXT, UI_C_TOOL_TEXT);
	lv_obj_set_width(cap, 80);
	lv_label_set_long_mode(cap, LV_LABEL_LONG_CLIP);
	lv_obj_set_style_text_align(cap, LV_TEXT_ALIGN_CENTER, 0);
	if (caption_out != NULL)
		*caption_out = cap;
	return tile;
}

static void build_toolbar(lv_obj_t *scr)
{
	lv_obj_t *bar = ui_box(scr, 0, C_TOOLBAR_Y, UI_MAIN_W, C_TOOLBAR_H, UI_C_TOOLBAR_BG);

	lv_obj_set_style_bg_grad_color(bar, lv_color_hex(UI_C_TOOLBAR_BG2), 0);
	lv_obj_set_style_bg_grad_dir(bar, LV_GRAD_DIR_VER, 0);

	G_UI.tool_connect_tile = tool(bar, 10, LV_SYMBOL_POWER, "Connect", on_connect, &G_UI.tool_connect_text);
	tool(bar, 88, LV_SYMBOL_WIFI, "Remote", NULL, NULL);
	tool(bar, 166, LV_SYMBOL_LIST, "Memory", NULL, NULL);
	tool(bar, 244, LV_SYMBOL_AUDIO, "Voice", NULL, NULL);
	tool(bar, 322, LV_SYMBOL_KEYBOARD, "CW Keyer", NULL, NULL);
	tool(bar, 400, LV_SYMBOL_IMAGE, "Scope(MAIN)", NULL, NULL);
	tool(bar, 478, LV_SYMBOL_IMAGE, "Scope(SUB)", NULL, NULL);
	tool(bar, 556, LV_SYMBOL_SETTINGS, "Set Mode", NULL, NULL);
	tool(bar, 634, LV_SYMBOL_EDIT, "Connect Set", on_connect_set, NULL);
	tool(bar, 712, LV_SYMBOL_CLOSE, "Exit", on_quit, NULL);
}

//
// Left button column
//

static void build_left(lv_obj_t *body)
{
	static const struct {
		const char *text;
		int32_t y;
		int32_t h;
		bool led;
	} C_BTNS[] = {
		{ "TRANSMIT", 20, 34, false },
		{ "TUNER", 78, 22, true }, { "TUNE", 112, 22, false }, { "ANT", 146, 22, true },
		{ "MONI", 179, 22, true }, { "BK-IN", 213, 22, true },
		{ "P.AMP", 261, 22, true }, { "ATT", 295, 22, true }, { "IP+", 329, 22, true },
		{ "AGC", 362, 22, false },
		{ "NB", 409, 22, true }, { "NR", 443, 22, true },
		{ "COMP", 490, 22, true }, { "TBW", 524, 22, false },
		{ "MIC SET", 572, 22, false }, { "SET", 605, 22, false },
	};

	for (size_t i = 0; i < sizeof(C_BTNS) / sizeof(C_BTNS[0]); i++)
		ui_button(body, 12, C_BTNS[i].y, 75, C_BTNS[i].h, C_BTNS[i].text, C_BTNS[i].led);
}

//
// LCD: meters (tick rows with a scale)
//

static void meter_row(lv_obj_t *lcd, int32_t x, int32_t y, int32_t w)
{
	const int32_t step = w / C_METER_TICKS;

	for (int32_t i = 0; i < C_METER_TICKS; i++) {
		const int32_t h = (i % 5 == 0) ? 9 : 6;

		ui_box(lcd, x + i * step, y + 9 - h, step > 2 ? step - 1 : 1, h, UI_C_LCD_DIM);
	}
}

static void build_meters(lv_obj_t *lcd)
{
	//
	// MAIN: S / Po, then ALC, COMP, SWR
	//
	ui_text(lcd, 48, 268, "1     3     5     7     9", UI_F_SMALL, UI_C_LCD_SCALE);
	ui_text(lcd, 196, 268, "+20   +40   +60dB", UI_F_SMALL, UI_C_LCD_SCALE_HOT);
	ui_text(lcd, 12, 285, "S/Po", UI_F_SMALL, UI_C_LCD_SCALE);
	meter_row(lcd, 48, 284, 240);
	ui_text(lcd, 48, 296, "0      10      25      50      100%", UI_F_SMALL, UI_C_LCD_SCALE);
	ui_text(lcd, 12, 309, "ALC", UI_F_SMALL, UI_C_LCD_SCALE);
	meter_row(lcd, 48, 309, 120);
	ui_text(lcd, 12, 323, "COMP", UI_F_SMALL, UI_C_LCD_SCALE);
	meter_row(lcd, 48, 323, 180);
	ui_text(lcd, 88, 332, "5      10      15      20", UI_F_SMALL, UI_C_LCD_SCALE);
	ui_text(lcd, 12, 345, "SWR", UI_F_SMALL, UI_C_LCD_SCALE);
	meter_row(lcd, 48, 345, 180);
	ui_text(lcd, 56, 354, "1.5    2    2.5    3", UI_F_SMALL, UI_C_LCD_SCALE);

	//
	// SUB: S only
	//
	ui_text(lcd, C_SUB_X + 72, 268, "1     3     5     7     9", UI_F_SMALL, UI_C_LCD_DIM);
	ui_text(lcd, C_SUB_X + 220, 268, "+20   +40   +60dB", UI_F_SMALL, UI_C_LCD_DIM);
	ui_text(lcd, C_SUB_X + 58, 285, "S", UI_F_SMALL, UI_C_LCD_DIM);
	meter_row(lcd, C_SUB_X + 72, 284, 240);
}

//
// LCD: one receiver half. off: the x offset of the half
//

static void rx_tag(struct rx_lcd *r, lv_obj_t *lcd, int32_t x, int32_t y, int32_t w, const char *text,
		enum ui_tag_style st)
{
	lv_obj_t *t = ui_tag(lcd, x, y, w, text, st);

	if (r->ntags < sizeof(r->tags) / sizeof(r->tags[0]))
		r->tags[r->ntags++] = t;
}

static void build_rx(lv_obj_t *lcd, struct rx_lcd *r, int32_t off, bool main_rx)
{
	const int32_t x0 = off + (main_rx ? 0 : 10);

	rx_tag(r, lcd, x0 + 8, 30, 0, "BW 3.6k", UI_TAG_BOX);
	rx_tag(r, lcd, x0 + 96, 30, 0, "SFT        0", UI_TAG_BOX);
	rx_tag(r, lcd, x0 + 8, 54, 0, "ANT1", UI_TAG_FILL);
	rx_tag(r, lcd, x0 + 104, 54, 0, "P.AMP", UI_TAG_DIM);
	rx_tag(r, lcd, x0 + 176, 54, 0, "ATT", UI_TAG_DIM);
	rx_tag(r, lcd, x0 + 238, 54, 0, "NOTCH", UI_TAG_DIM);
	rx_tag(r, lcd, x0 + 44, 78, 0, main_rx ? "AGC-SLOW" : "AGC-VR", UI_TAG_BOX);
	rx_tag(r, lcd, x0 + 236, 78, 0, "NB", UI_TAG_DIM);
	rx_tag(r, lcd, x0 + 272, 78, 0, "NR", UI_TAG_DIM);
	rx_tag(r, lcd, x0 + 120, 102, 0, "VSC", UI_TAG_DIM);

	r->mode = ui_tag(lcd, x0 + (main_rx ? 52 : 72), 128, 92, "---", UI_TAG_FILL);
	lv_obj_set_style_text_font(r->mode, UI_F_MODE, 0);
	r->filter = ui_tag(lcd, x0 + (main_rx ? 150 : 170), 130, 66, "FIL-", UI_TAG_BOX);
	lv_label_set_long_mode(r->filter, LV_LABEL_LONG_CLIP);
	r->step = ui_tag(lcd, x0 + (main_rx ? 222 : 242), 130, 0, "TS-100", UI_TAG_BOX);

	if (main_rx) {
		ui_tag(lcd, x0 + 306, 130, 0, "RIT", UI_TAG_DIM);
		ui_tag(lcd, x0 + 348, 130, 0, "dTX", UI_TAG_DIM);
	}

	r->freq = ui_text(lcd, x0 + (main_rx ? 76 : 120), main_rx ? 160 : 168, "--.---.--",
		main_rx ? UI_F_FREQ : UI_F_SUBFREQ, main_rx ? UI_C_LCD_TEXT : UI_C_LCD_DIM);

	ui_tag(lcd, x0 + (main_rx ? 10 : 40), 208, 0, "MEMO", UI_TAG_BOX);
	ui_tag(lcd, x0 + (main_rx ? 10 : 40), 228, 0, "GROUP", UI_TAG_BOX);
	ui_text(lcd, x0 + (main_rx ? 84 : 112), 210, "1: - BLANK -", UI_F_TAG, UI_C_LCD_TEXT);
	ui_text(lcd, x0 + (main_rx ? 84 : 112), 230, "1:", UI_F_TAG, UI_C_LCD_TEXT);
}

static void build_lcd(lv_obj_t *body)
{
	lv_obj_t *frame = ui_panel(body, C_LCD_X - 4, C_LCD_Y - 2, C_LCD_W + 8, 420, NULL);
	lv_obj_t *lcd = ui_box(frame, 3, 2, C_LCD_W, C_LCD_H, UI_C_LCD_BG);
	static const char *const C_MODES[] = { "SSB", "CW", "RTTY", "PSK", "AM", "FM" };

	G_UI.lcd = lcd;
	ui_text(lcd, 10, 6, "wfba2", UI_F_TAG, UI_C_LCD_TEXT);
	G_UI.model = ui_text(lcd, 400, 8, "REMOTE CONTROL SOFTWARE", UI_F_TEXT, UI_C_LCD_TEXT);

	G_UI.tx_lamp = ui_tag(lcd, 10, 118, 34, "TX", UI_TAG_DIM);
	G_UI.rx_lamp = ui_tag(lcd, 10, 140, 34, "RX", UI_TAG_DIM);

	build_rx(lcd, &G_UI.rx[0], 0, true);
	build_rx(lcd, &G_UI.rx[1], C_SUB_X, false);

	ui_tag(lcd, 290, 176, 86, "DUAL-W", UI_TAG_DIM);
	ui_tag(lcd, 290, 224, 86, "SPLIT", UI_TAG_DIM);
	ui_tag(lcd, 370, 340, 0, "TBW MID", UI_TAG_DIM);
	ui_tag(lcd, 456, 340, 0, "BKIN", UI_TAG_DIM);
	build_meters(lcd);

	ui_text(frame, 0, C_LCD_H + 4, "MODE", UI_F_BUTTON, UI_C_PANEL_TITLE);
	lv_obj_set_width(lv_obj_get_child(frame, -1), C_LCD_W + 8);
	lv_obj_set_style_text_align(lv_obj_get_child(frame, -1), LV_TEXT_ALIGN_CENTER, 0);
	for (size_t i = 0; i < sizeof(C_MODES) / sizeof(C_MODES[0]); i++)
		ui_button(frame, 14 + (int32_t)i * 113, C_LCD_H + 24, 75, 22, C_MODES[i], false);
}

//
// Band column
//

static void build_band(lv_obj_t *body)
{
	static const char *const C_BANDS[] = { "1.8", "3.5", "7", "10", "14", "18", "21", "24", "28", "50" };
	lv_obj_t *p = ui_panel(body, 774, 10, 70, 410, "BAND");

	for (size_t i = 0; i < sizeof(C_BANDS) / sizeof(C_BANDS[0]); i++)
		ui_button(p, 9, 30 + (int32_t)i * 31, 52, 20, C_BANDS[i], false);
	ui_button(p, 9, 383, 52, 20, "GENE", false);
}

//
// FILTER / NOTCH panel (MAIN left, SUB right)
//

static void build_filter(lv_obj_t *body)
{
	lv_obj_t *p = ui_panel(body, 854, 10, 238, 410, "FILTER");

	for (int side = 0; side < 2; side++) {
		const int32_t x = side == 0 ? 20 : 144;

		ui_button(p, x, 30, 74, 20, "FILTER", false);
		ui_slider(p, x + 4, 76, 66, 128);
		ui_slider(p, x + 4, 103, 66, 128);
		ui_button(p, x, 122, 74, 20, "PBT-CLR", true);
		ui_slider(p, x + 4, 196, 66, 128);
		ui_button(p, x, 214, 74, 20, "NOTCH", true);
		ui_button(p, x, 273, 74, 20, "APF", true);
		ui_button(p, x, 304, 74, 20, "TPF", true);
		ui_button(p, x, 336, 74, 20, "DIGI-SEL", true);
		ui_button(p, x, 381, 74, 20, side == 0 ? "TONE" : "VSC", true);
	}
	ui_text(p, 40, 54, "MAIN --- TWIN-PBT --- SUB", UI_F_SMALL, UI_C_PANEL_TITLE);
	ui_text(p, 52, 172, "MAIN --- NOTCH --- SUB", UI_F_SMALL, UI_C_PANEL_TITLE);
}

//
// Lower panels
//

static void build_gains(lv_obj_t *body, int32_t x, const char *title)
{
	lv_obj_t *p = ui_panel(body, x, 475, 168, 163, title);

	ui_text(p, 62, 26, "RF GAIN", UI_F_SMALL, UI_C_PANEL_TITLE);
	ui_slider(p, 24, 44, 120, 230);
	ui_text(p, 76, 60, "SQL", UI_F_SMALL, UI_C_PANEL_TITLE);
	ui_slider(p, 24, 78, 120, 40);
	ui_text(p, 80, 94, "AF", UI_F_SMALL, UI_C_PANEL_TITLE);
	ui_slider(p, 24, 112, 120, 150);
	ui_button(p, 46, 132, 74, 20, "MUTE", true);
}

static void build_lower(lv_obj_t *body)
{
	lv_obj_t *p;

	//
	// RF POWER / CW PITCH
	//
	p = ui_panel(body, 102, 428, 354, 40, NULL);
	ui_text(p, 56, 4, "RF POWER", UI_F_SMALL, UI_C_PANEL_TITLE);
	ui_slider(p, 22, 24, 120, 20);
	ui_text(p, 238, 4, "CW PITCH", UI_F_SMALL, UI_C_PANEL_TITLE);
	ui_slider(p, 210, 24, 120, 128);

	build_gains(body, 102, "MAIN");
	build_gains(body, 288, "SUB");

	//
	// DUAL-W / SPLIT and MEMORY
	//
	p = ui_panel(body, 473, 428, 194, 210, NULL);
	ui_button(p, 12, 8, 76, 22, "DUAL-W", true);
	ui_button(p, 106, 8, 76, 22, "SPLIT", true);
	ui_text(p, 0, 50, "MEMORY", UI_F_BUTTON, UI_C_PANEL_TITLE);
	lv_obj_set_width(lv_obj_get_child(p, -1), 194);
	lv_obj_set_style_text_align(lv_obj_get_child(p, -1), LV_TEXT_ALIGN_CENTER, 0);
	ui_button(p, 12, 76, 72, 22, "MP-W", false);
	ui_button(p, 106, 76, 72, 22, "MP-R", false);
	ui_text(p, 26, 106, "MEMO", UI_F_TEXT, UI_C_PANEL_TITLE);
	ui_text(p, 116, 106, "GROUP", UI_F_TEXT, UI_C_PANEL_TITLE);
	ui_button(p, 12, 124, 34, 22, LV_SYMBOL_DOWN, false);
	ui_button(p, 52, 124, 34, 22, LV_SYMBOL_UP, false);
	ui_button(p, 106, 124, 34, 22, LV_SYMBOL_DOWN, false);
	ui_button(p, 146, 124, 34, 22, LV_SYMBOL_UP, false);
	ui_text(p, 12, 148, "DOWN   UP", UI_F_SMALL, UI_C_PANEL_TITLE);
	ui_text(p, 106, 148, "DOWN   UP", UI_F_SMALL, UI_C_PANEL_TITLE);
	ui_button(p, 12, 172, 72, 22, "MW", false);
	ui_button(p, 106, 172, 72, 22, "M-CLR", false);

	//
	// VFO: MAIN / SUB, M=S, CHANGE, XFC, 1Hz, TS and the main dial
	//
	p = ui_panel(body, 682, 428, 200, 210, NULL);
	ui_button(p, 10, 8, 76, 22, "MAIN", true);
	ui_button(p, 116, 8, 76, 22, "SUB", true);
	ui_button(p, 10, 40, 76, 22, "M=S", false);
	ui_button(p, 116, 40, 76, 22, "CHANGE", false);
	ui_button(p, 10, 82, 50, 22, "XFC", true);
	ui_button(p, 10, 146, 50, 22, "1Hz", false);
	ui_button(p, 10, 180, 50, 22, "TS", false);
	ui_dial(p, 70, 74, 120);

	//
	// RIT / dTX / CLEAR and the RIT dial
	//
	p = ui_panel(body, 895, 428, 197, 100, NULL);
	ui_button(p, 12, 8, 74, 20, "RIT", true);
	ui_button(p, 12, 38, 74, 20, "dTX", true);
	ui_button(p, 12, 68, 74, 20, "CLEAR", false);
	ui_text(p, 126, 6, "RIT", UI_F_SMALL, UI_C_PANEL_TITLE);
	ui_dial(p, 108, 22, 60);

	//
	// SUB dial and TS
	//
	p = ui_panel(body, 895, 538, 197, 100, NULL);
	ui_dial(p, 96, 8, 84);
	ui_button(p, 38, 70, 50, 22, "TS", false);
}

//
// Window
//

void ui_main_create(lv_obj_t *scr, const struct ui_main_events *ev)
{
	lv_obj_t *body;

	memset(&G_UI, 0, sizeof(G_UI));
	G_UI.ev = ev;

	lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
	lv_obj_set_style_bg_color(scr, lv_color_hex(UI_C_BODY_BG), 0);
	lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);

	build_menu(scr);
	build_toolbar(scr);

	body = ui_box(scr, 0, C_BODY_Y, UI_MAIN_W, C_BODY_H, UI_C_BODY_BG);
	build_left(body);
	build_lcd(body);
	build_band(body);
	build_filter(body);
	build_lower(body);

	{
		lv_obj_t *bar = ui_box(scr, 0, C_STATUS_Y, UI_MAIN_W, C_STATUS_H, UI_C_STATUS_BG);

		G_UI.status = ui_text(bar, 8, 3, "Disconnected", UI_F_TEXT, UI_C_STATUS_TEXT);
	}
	ui_main_update(NULL);
}

void ui_main_set_status(const char *text)
{
	lv_label_set_text(G_UI.status, text);
}

//
// Frequency as RS-BA1 shows it: MHz.kHz.10Hz ("5.450.00")
//

static void format_freq(uint64_t hz, char *out, size_t size)
{
	snprintf(out, size, "%" PRIu64 ".%03u.%02u", hz / 1000000u, (unsigned int)((hz / 1000u) % 1000u),
		(unsigned int)((hz / 10u) % 100u));
}

static void update_rx(struct rx_lcd *r, const struct radio_rx *rx, bool connected, bool active)
{
	char text[32];
	const enum ui_tag_style box = connected ? UI_TAG_BOX : UI_TAG_DIM;

	if (connected && rx != NULL && rx->freq_valid[0]) {
		format_freq(rx->freq_hz[0], text, sizeof(text));
		lv_label_set_text(r->freq, text);
	} else {
		lv_label_set_text(r->freq, "--.---.--");
	}
	lv_obj_set_style_text_color(r->freq, lv_color_hex(connected && active ? UI_C_LCD_TEXT : UI_C_LCD_DIM), 0);

	if (connected && rx != NULL && rx->mode[0].valid) {
		ui_tag_set(r->mode, rx->mode[0].name, active ? UI_TAG_FILL : UI_TAG_BOX);
		ui_tag_set(r->filter, rx->mode[0].filter_name[0] != '\0' ? rx->mode[0].filter_name : "FIL-", box);
	} else {
		ui_tag_set(r->mode, "---", UI_TAG_DIM);
		ui_tag_set(r->filter, "FIL-", UI_TAG_DIM);
	}
	ui_tag_set(r->step, "TS-100", box);

	for (size_t i = 0; i < r->ntags; i++)
		lv_obj_set_style_opa(r->tags[i], connected ? LV_OPA_COVER : LV_OPA_40, 0);
}

void ui_main_update(const struct link_view *v)
{
	const bool connected = v != NULL && v->connected;
	const bool open = v != NULL && v->open;
	const int receivers = connected && v->radio.rig_valid ? v->radio.receivers : 1;
	const int active = connected && v->radio.rx_selected.valid ? v->radio.rx_selected.value : 0;

	//
	// Toolbar Connect: cyan caption and a blue tile while connected, amber while connecting
	//
	lv_obj_set_style_text_color(G_UI.tool_connect_text,
		lv_color_hex(connected ? UI_C_TOOL_ACTIVE : (open ? 0xffb020 : UI_C_TOOL_TEXT)), 0);
	lv_obj_set_style_bg_color(G_UI.tool_connect_tile, lv_color_hex(connected ? 0x1f6fc0 : UI_C_TOOL_TILE), 0);
	lv_obj_set_style_bg_grad_color(G_UI.tool_connect_tile, lv_color_hex(connected ? 0x0c3a78 : UI_C_TOOL_TILE2), 0);

	//
	// LCD
	//
	if (connected && v->radio.rig_valid) {
		char text[96];

		snprintf(text, sizeof(text), "REMOTE CONTROL SOFTWARE   %s", v->radio.model);
		lv_label_set_text(G_UI.model, text);
	} else {
		lv_label_set_text(G_UI.model, "REMOTE CONTROL SOFTWARE");
	}
	// The core's rx[0] is the selected receiver: put MAIN and SUB on their own halves
	update_rx(&G_UI.rx[0], connected ? &v->radio.rx[link_rx_index(&v->radio, 0)] : NULL, connected,
		active == 0);
	update_rx(&G_UI.rx[1], connected && receivers > 1 ? &v->radio.rx[link_rx_index(&v->radio, 1)] : NULL,
		connected && receivers > 1, active == 1);

	{
		const bool tx = connected && v->radio.transmit.valid && v->radio.transmit.value != 0;

		ui_tag_set(G_UI.tx_lamp, "TX", connected ? UI_TAG_BOX : UI_TAG_DIM);
		ui_tag_set(G_UI.rx_lamp, "RX", connected ? UI_TAG_BOX : UI_TAG_DIM);
		if (connected) {
			lv_obj_set_style_text_color(tx ? G_UI.tx_lamp : G_UI.rx_lamp,
				lv_color_hex(tx ? UI_C_LCD_TX : UI_C_LCD_RX), 0);
			lv_obj_set_style_border_color(tx ? G_UI.tx_lamp : G_UI.rx_lamp,
				lv_color_hex(tx ? UI_C_LCD_TX : UI_C_LCD_RX), 0);
		}
	}

	if (v != NULL)
		ui_main_set_status(v->text);
}
