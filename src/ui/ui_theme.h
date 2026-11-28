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
// Buttons (light, raised)
//

#define UI_C_BTN_TOP		0xf4f4f4
#define UI_C_BTN_BOTTOM		0xc4c4c4
#define UI_C_BTN_BORDER		0x7a7a7a
#define UI_C_BTN_TEXT		0x101010
#define UI_C_BTN_PRESSED	0xa8a8a8
#define UI_C_LED_OFF		0x8a8a8a
#define UI_C_LED_ON		0x1e8fff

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
