// SPDX-License-Identifier: GPL-3.0-or-later
//
// Colours and fonts of the RS-BA1 v2 look.
//

#pragma once

#include <lvgl.h>

//
// Window areas
//

#define UI_C_MENU_BG		0xf0f0f0
#define UI_C_MENU_TEXT		0x000000
#define UI_C_TOOLBAR_BG		0x2e2e2e
#define UI_C_TOOLBAR_BG2	0x1c1c1c
#define UI_C_TOOL_TILE		0x3a3a3a
#define UI_C_TOOL_TILE2		0x202020
#define UI_C_TOOL_TEXT		0xd8d8d8
#define UI_C_TOOL_ACTIVE	0x2ab4ff
#define UI_C_BODY_BG		0x181818
#define UI_C_STATUS_BG		0x101010
#define UI_C_STATUS_TEXT	0xb0b0b0

//
// Panels
//

#define UI_C_PANEL_BG		0x262626
#define UI_C_PANEL_BORDER	0x4a4a4a
#define UI_C_PANEL_TITLE	0xe8e8e8

//
// Buttons (RS-BA1: dark grey fading to black, a grey rim, light text; disabled a flat
// lighter grey; the selected MODE key blue)
//

#define UI_C_BTN_TOP		0x4a4a4a
#define UI_C_BTN_BOTTOM		0x000000
#define UI_C_BTN_GRAD_STOP	170		/* black from two thirds down */
#define UI_C_BTN_BORDER		0x6e6e6e
#define UI_C_BTN_TEXT		0xececec
#define UI_C_BTN_PRESSED	0x707070
#define UI_C_BTN_PRESSED2	0x202020
#define UI_C_BTN_OFF		0x6a6a6a	/* disabled */
#define UI_C_BTN_OFF2		0x505050
#define UI_C_BTN_OFF_TEXT	0xb4b4b4
#define UI_C_BTN_SEL		0x00aff2	/* selected (MODE) */
#define UI_C_BTN_SEL2		0x0069e4
#define UI_C_LED_OFF		0x909090
#define UI_C_LED_ON		0x00c9ff

//
// LCD
//

#define UI_C_LCD_BG		0x000000
#define UI_C_LCD_TEXT		0xf0f0f0
#define UI_C_LCD_DIM		0x5a5a5a
#define UI_C_LCD_BOX		0x9a9a9a
#define UI_C_LCD_FILL		0x2a63c8
#define UI_C_LCD_FILL2		0x163c86
#define UI_C_LCD_TX		0xff3030
#define UI_C_LCD_RX		0x30d040
#define UI_C_LCD_SCALE		0xd8d8d8
#define UI_C_LCD_SCALE_HOT	0xff4040

//
// Fonts
//

#define UI_F_SMALL		(&lv_font_montserrat_10)
#define UI_F_TEXT		(&lv_font_montserrat_12)
#define UI_F_BUTTON		(&lv_font_montserrat_14)
#define UI_F_TAG		(&lv_font_montserrat_16)
#define UI_F_MODE		(&lv_font_montserrat_20)
#define UI_F_SUBFREQ		(&lv_font_montserrat_24)
#define UI_F_FREQ		(&lv_font_montserrat_40)

//
// Call signs and D-STAR text: DejaVu Sans Mono (ui_font_mono_*.c), as Montserrat's I is
// a bare bar next to its 1 (PI1UTR); the call on the caller card bold
//

LV_FONT_DECLARE(ui_font_mono_12)
LV_FONT_DECLARE(ui_font_mono_14)
LV_FONT_DECLARE(ui_font_mono_16)
LV_FONT_DECLARE(ui_font_mono_20)
LV_FONT_DECLARE(ui_font_mono_24)

#define UI_F_CALL_TEXT		(&ui_font_mono_12)
#define UI_F_CALL_BUTTON	(&ui_font_mono_14)
#define UI_F_CALL_TAG		(&ui_font_mono_16)
#define UI_F_CALL_MODE		(&ui_font_mono_20)
#define UI_F_CALL_BIG		(&ui_font_mono_24)
