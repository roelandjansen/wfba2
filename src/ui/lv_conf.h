// SPDX-License-Identifier: GPL-3.0-or-later
//
// LVGL 9.2 configuration for wfba2: one desktop process, SDL2 windows,
// 32-bit colour, the built-in Montserrat fonts. Options not set here
// keep LVGL's defaults (lv_conf_internal.h).
//

#pragma once

#define LV_CONF_H

//
// Colour and memory
//

#define LV_COLOR_DEPTH			32
#define LV_USE_STDLIB_MALLOC		LV_STDLIB_CLIB
#define LV_USE_STDLIB_STRING		LV_STDLIB_CLIB
#define LV_USE_STDLIB_SPRINTF		LV_STDLIB_CLIB

//
// Operating system and refresh
//

#define LV_USE_OS			LV_OS_NONE
#define LV_DEF_REFR_PERIOD		16
#define LV_DPI_DEF			96

//
// Drawing
//

#define LV_USE_DRAW_SW			1
#define LV_DRAW_SW_COMPLEX		1

//
// Logging and asserts
//

#define LV_USE_LOG			0
#define LV_USE_ASSERT_NULL		1
#define LV_USE_ASSERT_MALLOC		1

//
// Fonts
//

#define LV_FONT_MONTSERRAT_8		1	/* the arc meter's small scale labels */
#define LV_FONT_MONTSERRAT_10		1
#define LV_FONT_MONTSERRAT_12		1
#define LV_FONT_MONTSERRAT_14		1
#define LV_FONT_MONTSERRAT_16		1
#define LV_FONT_MONTSERRAT_20		1
#define LV_FONT_MONTSERRAT_24		1
#define LV_FONT_MONTSERRAT_40		1
#define LV_FONT_DEFAULT			&lv_font_montserrat_14

//
// Widgets and extras
//

#define LV_USE_CANVAS			1
#define LV_USE_SCALE			1
#define LV_USE_SNAPSHOT			1
#define LV_USE_OBSERVER			0
#define LV_USE_SYSMON			0
#define LV_USE_THEME_DEFAULT		1
#define LV_THEME_DEFAULT_DARK		1

//
// SDL2 driver: windows, mouse, wheel and keyboard. The program handles window
// close and quit itself (SDL event filter), so the radio is always left cleanly
//

#define LV_USE_SDL			1
#define LV_SDL_INCLUDE_PATH		"ui_sdl_window.h"	/* SDL.h, windows with the screen's own pixels */
#define LV_SDL_RENDER_MODE		LV_DISPLAY_RENDER_MODE_DIRECT
#define LV_SDL_BUF_COUNT		1
#define LV_SDL_ACCELERATED		1
#define LV_SDL_FULLSCREEN		0
#define LV_SDL_DIRECT_EXIT		0
#define LV_SDL_MOUSEWHEEL_MODE		LV_SDL_MOUSEWHEEL_MODE_ENCODER
