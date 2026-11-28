// SPDX-License-Identifier: GPL-3.0-or-later
//
// RS-BA1 style building blocks: panels, raised buttons with an indicator,
// LCD tags, sliders and dials. Absolute positions, as the RS-BA1 window.
//

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <lvgl.h>

enum ui_tag_style {
	UI_TAG_PLAIN,		/* white text */
	UI_TAG_BOX,		/* white text in a grey frame */
	UI_TAG_FILL,		/* white text on blue */
	UI_TAG_DIM		/* grey text, grey frame: not available / off */
};

//
// Containers
//

lv_obj_t *ui_box(lv_obj_t *parent, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t bg);
lv_obj_t *ui_panel(lv_obj_t *parent, int32_t x, int32_t y, int32_t w, int32_t h, const char *title);
lv_obj_t *ui_text(lv_obj_t *parent, int32_t x, int32_t y, const char *text, const lv_font_t *font, uint32_t color);

//
// Buttons
//

lv_obj_t *ui_button(lv_obj_t *parent, int32_t x, int32_t y, int32_t w, int32_t h, const char *text, bool led);
void ui_button_set_led(lv_obj_t *btn, bool on);
void ui_button_on_click(lv_obj_t *btn, lv_event_cb_t cb, void *user);

//
// LCD
//

lv_obj_t *ui_tag(lv_obj_t *parent, int32_t x, int32_t y, int32_t w, const char *text, enum ui_tag_style st);
void ui_tag_set(lv_obj_t *tag, const char *text, enum ui_tag_style st);

//
// Controls
//

lv_obj_t *ui_slider(lv_obj_t *parent, int32_t x, int32_t y, int32_t w, int32_t value);
lv_obj_t *ui_dial(lv_obj_t *parent, int32_t x, int32_t y, int32_t d);
void ui_dial_set_angle(lv_obj_t *dial, int32_t deg);
