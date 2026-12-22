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
// A panel moved by dragging it where it shows nothing to press (its title, between the
// controls), kept inside its parent (2026-12-22: the Memory panel over the frequency)
void ui_panel_draggable(lv_obj_t *panel);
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

//
// Digits: a frequency in fixed cells (every digit as wide as the widest, so a value
// does not shift as it changes with a proportional font), right-aligned in w; the
// colour as set with ui_digits_set_color
//

#define UI_DIGITS_MAX	64	/* the clock: 55 characters */

lv_obj_t *ui_digits(lv_obj_t *parent, int32_t x, int32_t y, int32_t w, const lv_font_t *font, uint32_t color);
void ui_digits_set(lv_obj_t *d, const char *text);
void ui_digits_set_color(lv_obj_t *d, uint32_t color);
int32_t ui_digits_width(const lv_font_t *font, const char *text);	/* as laid out */

// The digit at p (screen coordinates): how many digits are right of it (0 the last one),
// upper true on its upper half; -1 when p is on no digit
int ui_digits_hit(lv_obj_t *d, const lv_point_t *p, bool *upper);
