// SPDX-License-Identifier: GPL-3.0-or-later
//
// Help > About. The versions come from build/<variant>/gen/version.h (mk/wfba2.mk).
//

#include "ui/ui_about.h"

#include <stdio.h>

#include "ui/ui_theme.h"
#include "ui/ui_widgets.h"
#include "version.h"

#define C_X	250
#define C_Y	170
#define C_W	600
#define C_H	260

static lv_obj_t *G_PANEL;

static void on_close(lv_event_t *e)
{
	(void)e;
	lv_obj_add_flag(G_PANEL, LV_OBJ_FLAG_HIDDEN);
}

void ui_about_create(lv_obj_t *screen)
{
	static const char *const C_LINES[] = {
		"A Linux remote control client for Icom LAN radios, in the style of RS-BA1 v2.",
		"Not affiliated with Icom.",
		"",
		"Radio protocol, audio and scope: libx6100_app, building on wfview's protocol",
		"work (copyright Elliott H. Liggett (W6EL) and Phil Taylor (M0VSE), GPLv3).",
		"",
		"Licence: GPL-3.0-or-later. LVGL (MIT), Opus (BSD), adpcm-xq (BSD), SDL2 (zlib).",
	};
	char version[128];
	lv_obj_t *b;

	G_PANEL = ui_panel(screen, C_X, C_Y, C_W, C_H, "ABOUT");
	ui_text(G_PANEL, 20, 34, "wfba2", UI_F_MODE, UI_C_PANEL_TITLE);
	snprintf(version, sizeof(version), "version %s, libx6100_app %s", WFBA2_VERSION, WFBA2_CORE_VERSION);
	ui_text(G_PANEL, 100, 40, version, UI_F_TEXT, UI_C_PANEL_TITLE);
	for (size_t i = 0; i < sizeof(C_LINES) / sizeof(C_LINES[0]); i++)
		ui_text(G_PANEL, 20, 72 + (int32_t)i * 18, C_LINES[i], UI_F_TEXT, UI_C_PANEL_TITLE);
	b = ui_button(G_PANEL, C_W - 116, C_H - 44, 96, 24, "CLOSE", false);
	lv_obj_set_style_text_font(b, UI_F_TEXT, 0);
	ui_button_on_click(b, on_close, NULL);
	lv_obj_add_flag(G_PANEL, LV_OBJ_FLAG_HIDDEN);
}

void ui_about_toggle(void)
{
	if (G_PANEL == NULL)
		return;
	if (!lv_obj_has_flag(G_PANEL, LV_OBJ_FLAG_HIDDEN)) {
		lv_obj_add_flag(G_PANEL, LV_OBJ_FLAG_HIDDEN);
		return;
	}
	lv_obj_remove_flag(G_PANEL, LV_OBJ_FLAG_HIDDEN);
	lv_obj_move_foreground(G_PANEL);
}

bool ui_about_open(void)
{
	return G_PANEL != NULL && !lv_obj_has_flag(G_PANEL, LV_OBJ_FLAG_HIDDEN);
}
