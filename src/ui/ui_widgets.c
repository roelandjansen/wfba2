// SPDX-License-Identifier: GPL-3.0-or-later
//
// RS-BA1 style building blocks.
//

#include "ui/ui_widgets.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "ui/ui_theme.h"

//
// Containers
//

// A plain rectangle without theme decoration, scrolling or padding
static void plain(lv_obj_t *o)
{
	lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
	lv_obj_set_style_pad_all(o, 0, 0);
	lv_obj_set_style_radius(o, 0, 0);
	lv_obj_set_style_border_width(o, 0, 0);
	lv_obj_set_style_shadow_width(o, 0, 0);
	lv_obj_set_style_outline_width(o, 0, 0);
}

lv_obj_t *ui_box(lv_obj_t *parent, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t bg)
{
	lv_obj_t *o = lv_obj_create(parent);

	plain(o);
	lv_obj_set_pos(o, x, y);
	lv_obj_set_size(o, w, h);
	lv_obj_set_style_bg_color(o, lv_color_hex(bg), 0);
	lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
	return o;
}

lv_obj_t *ui_text(lv_obj_t *parent, int32_t x, int32_t y, const char *text, const lv_font_t *font, uint32_t color)
{
	lv_obj_t *l = lv_label_create(parent);

	lv_label_set_text(l, text);
	lv_obj_set_pos(l, x, y);
	lv_obj_set_style_text_font(l, font, 0);
	lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
	return l;
}

lv_obj_t *ui_panel(lv_obj_t *parent, int32_t x, int32_t y, int32_t w, int32_t h, const char *title)
{
	lv_obj_t *p = ui_box(parent, x, y, w, h, UI_C_PANEL_BG);

	lv_obj_set_style_border_width(p, 1, 0);
	lv_obj_set_style_border_color(p, lv_color_hex(UI_C_PANEL_BORDER), 0);
	lv_obj_set_style_radius(p, 3, 0);
	if (title != NULL) {
		lv_obj_t *t = ui_text(p, 0, 3, title, UI_F_BUTTON, UI_C_PANEL_TITLE);

		lv_obj_set_width(t, w);
		lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
	}
	return p;
}

// The drag from where it started: the pointer and the panel then, the panel moved by what
// the pointer moved since (2026-12-22: by LVGL's per-event vector it lagged behind, about
// 60 %, the screen's scrolling took the rest)
static struct {
	lv_point_t from;
	int32_t x;
	int32_t y;
} G_DRAG;

static void on_panel_drag(lv_event_t *e)
{
	lv_obj_t *p = lv_event_get_current_target(e);
	lv_obj_t *parent = lv_obj_get_parent(p);
	lv_indev_t *in = lv_indev_active();
	lv_point_t at;
	int32_t x;
	int32_t y;

	if (in == NULL || parent == NULL)
		return;
	lv_indev_get_point(in, &at);
	if (lv_event_get_code(e) == LV_EVENT_PRESSED) {
		G_DRAG.from = at;
		G_DRAG.x = lv_obj_get_x(p);
		G_DRAG.y = lv_obj_get_y(p);
		return;
	}
	x = G_DRAG.x + (at.x - G_DRAG.from.x);
	y = G_DRAG.y + (at.y - G_DRAG.from.y);
	// Inside the parent: never off the window
	if (x > lv_obj_get_width(parent) - lv_obj_get_width(p))
		x = lv_obj_get_width(parent) - lv_obj_get_width(p);
	if (y > lv_obj_get_height(parent) - lv_obj_get_height(p))
		y = lv_obj_get_height(parent) - lv_obj_get_height(p);
	if (x < 0)
		x = 0;
	if (y < 0)
		y = 0;
	lv_obj_set_pos(p, x, y);
}

void ui_panel_draggable(lv_obj_t *panel)
{
	lv_obj_add_flag(panel, LV_OBJ_FLAG_CLICKABLE);
	lv_obj_remove_flag(panel, LV_OBJ_FLAG_SCROLLABLE);
	lv_obj_remove_flag(panel, LV_OBJ_FLAG_SCROLL_CHAIN);	/* no screen scrolling with it */
	lv_obj_add_event_cb(panel, on_panel_drag, LV_EVENT_PRESSED, NULL);
	lv_obj_add_event_cb(panel, on_panel_drag, LV_EVENT_PRESSING, NULL);
}

//
// Buttons: dark gradient, light text, optional indicator bar on the left; CHECKED
// is the selected key (blue), DISABLED a flat grey
//

lv_obj_t *ui_button(lv_obj_t *parent, int32_t x, int32_t y, int32_t w, int32_t h, const char *text, bool led)
{
	lv_obj_t *b = lv_button_create(parent);
	lv_obj_t *l;

	plain(b);
	lv_obj_set_pos(b, x, y);
	lv_obj_set_size(b, w, h);
	lv_obj_set_style_radius(b, 4, 0);
	lv_obj_set_style_border_width(b, 1, 0);
	lv_obj_set_style_border_color(b, lv_color_hex(UI_C_BTN_BORDER), 0);
	lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
	lv_obj_set_style_bg_color(b, lv_color_hex(UI_C_BTN_TOP), 0);
	lv_obj_set_style_bg_grad_color(b, lv_color_hex(UI_C_BTN_BOTTOM), 0);
	lv_obj_set_style_bg_grad_dir(b, LV_GRAD_DIR_VER, 0);
	lv_obj_set_style_bg_grad_stop(b, UI_C_BTN_GRAD_STOP, 0);
	lv_obj_set_style_bg_color(b, lv_color_hex(UI_C_BTN_PRESSED), LV_STATE_PRESSED);
	lv_obj_set_style_bg_grad_color(b, lv_color_hex(UI_C_BTN_PRESSED2), LV_STATE_PRESSED);
	lv_obj_set_style_bg_color(b, lv_color_hex(UI_C_BTN_SEL), LV_STATE_CHECKED);
	lv_obj_set_style_bg_grad_color(b, lv_color_hex(UI_C_BTN_SEL2), LV_STATE_CHECKED);
	lv_obj_set_style_bg_grad_stop(b, 255, LV_STATE_CHECKED);
	lv_obj_set_style_bg_color(b, lv_color_hex(UI_C_BTN_OFF), LV_STATE_DISABLED);
	lv_obj_set_style_bg_grad_color(b, lv_color_hex(UI_C_BTN_OFF2), LV_STATE_DISABLED);
	lv_obj_set_style_bg_grad_stop(b, 255, LV_STATE_DISABLED);
	lv_obj_set_style_text_color(b, lv_color_hex(UI_C_BTN_TEXT), 0);
	lv_obj_set_style_text_color(b, lv_color_hex(0xffffff), LV_STATE_CHECKED);
	lv_obj_set_style_text_color(b, lv_color_hex(UI_C_BTN_OFF_TEXT), LV_STATE_DISABLED);
	lv_obj_set_style_text_font(b, UI_F_BUTTON, 0);

	l = lv_label_create(b);
	lv_label_set_text(l, text);
	lv_obj_center(l);
	if (led) {
		lv_obj_t *bar = ui_box(b, 3, 3, 5, h - 8, UI_C_LED_OFF);

		lv_obj_set_style_radius(bar, 1, 0);
		lv_obj_add_flag(bar, LV_OBJ_FLAG_EVENT_BUBBLE);
		lv_obj_remove_flag(bar, LV_OBJ_FLAG_CLICKABLE);
		lv_obj_set_user_data(b, bar);
		lv_obj_align(l, LV_ALIGN_CENTER, 3, 0);
	}
	return b;
}

void ui_button_set_led(lv_obj_t *btn, bool on)
{
	lv_obj_t *bar = lv_obj_get_user_data(btn);
	const intptr_t state = on ? 2 : 1;	/* in the bar's user data: only a change redraws */

	if (bar == NULL || (intptr_t)lv_obj_get_user_data(bar) == state)
		return;
	lv_obj_set_user_data(bar, (void *)state);
	lv_obj_set_style_bg_color(bar, lv_color_hex(on ? UI_C_LED_ON : UI_C_LED_OFF), 0);
}

void ui_button_on_click(lv_obj_t *btn, lv_event_cb_t cb, void *user)
{
	lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, user);
}

//
// LCD tags
//

lv_obj_t *ui_tag(lv_obj_t *parent, int32_t x, int32_t y, int32_t w, const char *text, enum ui_tag_style st)
{
	lv_obj_t *t = lv_label_create(parent);

	lv_obj_set_pos(t, x, y);
	if (w > 0)
		lv_obj_set_width(t, w);
	lv_obj_set_style_text_font(t, UI_F_TAG, 0);
	lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_style_pad_hor(t, 4, 0);
	lv_obj_set_style_pad_ver(t, 1, 0);
	lv_obj_set_style_radius(t, 2, 0);
	ui_tag_set(t, text, st);
	return t;
}

void ui_tag_set(lv_obj_t *tag, const char *text, enum ui_tag_style st)
{
	const bool framed = st == UI_TAG_BOX || st == UI_TAG_DIM;

	// The style in the tag's user data (style + 1): the same text and style again is no
	// change, so a poll does not redraw the LCD
	if ((intptr_t)lv_obj_get_user_data(tag) == (intptr_t)st + 1 && strcmp(lv_label_get_text(tag), text) == 0)
		return;
	lv_obj_set_user_data(tag, (void *)((intptr_t)st + 1));

	lv_label_set_text(tag, text);
	lv_obj_set_style_text_color(tag, lv_color_hex(st == UI_TAG_DIM ? UI_C_LCD_DIM : UI_C_LCD_TEXT), 0);
	lv_obj_set_style_border_width(tag, framed ? 1 : 0, 0);
	lv_obj_set_style_border_color(tag, lv_color_hex(st == UI_TAG_DIM ? UI_C_LCD_DIM : UI_C_LCD_BOX), 0);
	lv_obj_set_style_bg_opa(tag, st == UI_TAG_FILL ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
	lv_obj_set_style_bg_color(tag, lv_color_hex(UI_C_LCD_FILL), 0);
	lv_obj_set_style_bg_grad_color(tag, lv_color_hex(UI_C_LCD_FILL2), 0);
	lv_obj_set_style_bg_grad_dir(tag, LV_GRAD_DIR_VER, 0);
}

//
// Controls
//

lv_obj_t *ui_slider(lv_obj_t *parent, int32_t x, int32_t y, int32_t w, int32_t value)
{
	lv_obj_t *s = lv_slider_create(parent);

	lv_obj_set_pos(s, x, y);
	lv_obj_set_size(s, w, 4);
	lv_slider_set_range(s, 0, 255);
	lv_obj_set_ext_click_area(s, 8);	/* 4 high: the wheel (and a click) finds it near */
	lv_slider_set_value(s, value, LV_ANIM_OFF);
	lv_obj_set_style_bg_color(s, lv_color_hex(0x8c8c8c), LV_PART_MAIN);
	lv_obj_set_style_bg_opa(s, LV_OPA_COVER, LV_PART_MAIN);
	lv_obj_set_style_radius(s, 1, LV_PART_MAIN);
	lv_obj_set_style_bg_opa(s, LV_OPA_TRANSP, LV_PART_INDICATOR);
	lv_obj_set_style_bg_color(s, lv_color_hex(UI_C_BTN_TOP), LV_PART_KNOB);
	lv_obj_set_style_bg_grad_color(s, lv_color_hex(UI_C_BTN_BOTTOM), LV_PART_KNOB);
	lv_obj_set_style_bg_grad_dir(s, LV_GRAD_DIR_VER, LV_PART_KNOB);
	lv_obj_set_style_border_width(s, 1, LV_PART_KNOB);
	lv_obj_set_style_border_color(s, lv_color_hex(UI_C_BTN_BORDER), LV_PART_KNOB);
	lv_obj_set_style_radius(s, 2, LV_PART_KNOB);
	lv_obj_set_style_pad_hor(s, 8, LV_PART_KNOB);
	lv_obj_set_style_pad_ver(s, 5, LV_PART_KNOB);
	return s;
}

// A round knob: dark body, lighter rim, a finger dimple near the top
lv_obj_t *ui_dial(lv_obj_t *parent, int32_t x, int32_t y, int32_t d)
{
	lv_obj_t *k = ui_box(parent, x, y, d, d, 0x101010);
	lv_obj_t *dot;
	const int32_t dd = d / 4;

	lv_obj_set_style_radius(k, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_grad_color(k, lv_color_hex(0x000000), 0);
	lv_obj_set_style_bg_grad_dir(k, LV_GRAD_DIR_VER, 0);
	lv_obj_set_style_border_width(k, 2, 0);
	lv_obj_set_style_border_color(k, lv_color_hex(0x9a9a9a), 0);

	dot = ui_box(k, (d - dd) / 2, d / 8, dd, dd, 0x2a2a2a);
	lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_border_width(dot, 1, 0);
	lv_obj_set_style_border_color(dot, lv_color_hex(0x6a6a6a), 0);
	lv_obj_remove_flag(dot, LV_OBJ_FLAG_CLICKABLE);
	lv_obj_set_user_data(k, dot);

	//
	// Dragged round with the mouse: keep the press while the pointer leaves it
	//
	lv_obj_add_flag(k, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_PRESS_LOCK);
	lv_obj_remove_flag(k, LV_OBJ_FLAG_SCROLL_CHAIN | LV_OBJ_FLAG_GESTURE_BUBBLE);
	return k;
}

// The dimple at an angle (degrees clockwise from the top)
void ui_dial_set_angle(lv_obj_t *dial, int32_t deg)
{
	lv_obj_t *dot = lv_obj_get_user_data(dial);
	const int32_t d = lv_obj_get_width(dial);
	const int32_t dd = d / 4;
	const float r = (float)(d / 2 - d / 8 - dd / 2);
	const float rad = (float)deg * 3.14159265f / 180.0f;

	if (dot == NULL)
		return;
	lv_obj_set_pos(dot, (d - dd) / 2 + (int32_t)(r * sinf(rad)),
		(d - dd) / 2 - (int32_t)(r * cosf(rad)));
}

//
// Digits: one label per character in a plain box; the text kept in the box's user data
// (a change of the same text redraws nothing)
//

struct digits {
	char text[UI_DIGITS_MAX + 1];
	uint32_t color;
};

static int32_t cell_width(const lv_font_t *font, char c)
{
	static const lv_font_t *last_font;
	static int32_t last_digit;

	// Digits, and a space as wide as one: numbers padded with spaces keep their places
	// (the status bar's network figures, 2026-11-29)
	if ((c >= '0' && c <= '9') || c == ' ') {
		if (font != last_font) {
			last_digit = 0;
			for (char k = '0'; k <= '9'; k++) {
				const int32_t gw = (int32_t)lv_font_get_glyph_width(font, (uint32_t)k, 0);

				if (gw > last_digit)
					last_digit = gw;
			}
			last_font = font;
		}
		return last_digit;
	}
	return (int32_t)lv_font_get_glyph_width(font, (uint32_t)(unsigned char)c, 0);
}

int32_t ui_digits_width(const lv_font_t *font, const char *text)
{
	int32_t w = 0;

	for (size_t i = 0; text[i] != '\0' && i < UI_DIGITS_MAX; i++)
		w += cell_width(font, text[i]);
	return w;
}

static void on_digits_delete(lv_event_t *e)
{
	lv_free(lv_event_get_user_data(e));
}

lv_obj_t *ui_digits(lv_obj_t *parent, int32_t x, int32_t y, int32_t w, const lv_font_t *font, uint32_t color)
{
	lv_obj_t *d = lv_obj_create(parent);
	struct digits *st = lv_malloc_zeroed(sizeof(*st));

	lv_obj_remove_style_all(d);
	plain(d);
	lv_obj_remove_flag(d, LV_OBJ_FLAG_CLICKABLE);
	lv_obj_add_flag(d, LV_OBJ_FLAG_EVENT_BUBBLE);
	lv_obj_set_pos(d, x, y);
	lv_obj_set_size(d, w, lv_font_get_line_height(font));
	lv_obj_set_style_text_font(d, font, 0);
	lv_obj_set_style_text_color(d, lv_color_hex(color), 0);
	if (st != NULL)
		st->color = color;
	lv_obj_set_user_data(d, st);
	lv_obj_add_event_cb(d, on_digits_delete, LV_EVENT_DELETE, st);
	for (int i = 0; i < UI_DIGITS_MAX; i++) {
		lv_obj_t *l = lv_label_create(d);

		lv_label_set_text(l, "");
		lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
		lv_obj_add_flag(l, LV_OBJ_FLAG_HIDDEN);
	}
	return d;
}

void ui_digits_set(lv_obj_t *d, const char *text)
{
	struct digits *st = lv_obj_get_user_data(d);
	const lv_font_t *font = lv_obj_get_style_text_font(d, 0);
	const size_t n = strlen(text) < UI_DIGITS_MAX ? strlen(text) : UI_DIGITS_MAX;
	int32_t x = lv_obj_get_width(d);

	if (st == NULL || strncmp(st->text, text, sizeof(st->text)) == 0)
		return;
	snprintf(st->text, sizeof(st->text), "%.*s", (int)n, text);

	// From the right: the last character in the last cell
	for (size_t i = 0; i < UI_DIGITS_MAX; i++) {
		lv_obj_t *l = lv_obj_get_child(d, (int32_t)i);

		if (i >= n) {
			lv_obj_add_flag(l, LV_OBJ_FLAG_HIDDEN);
			continue;
		}
		{
			const char c = text[n - 1 - i];
			const char s[2] = { c, '\0' };
			const int32_t cw = cell_width(font, c);

			x -= cw;
			lv_label_set_text(l, s);
			lv_obj_set_pos(l, x, 0);
			lv_obj_set_width(l, cw);
			lv_obj_remove_flag(l, LV_OBJ_FLAG_HIDDEN);
		}
	}
}

int ui_digits_hit(lv_obj_t *d, const lv_point_t *p, bool *upper)
{
	struct digits *st = lv_obj_get_user_data(d);
	const lv_font_t *font = lv_obj_get_style_text_font(d, 0);
	const size_t n = st != NULL ? strlen(st->text) : 0;
	lv_area_t a;
	int32_t x;
	int right = 0;

	if (n == 0)
		return -1;
	lv_obj_get_coords(d, &a);
	if (p->y < a.y1 || p->y > a.y2)
		return -1;
	*upper = p->y < a.y1 + (a.y2 - a.y1) / 2;

	// The cells from the right, as ui_digits_set lays them out
	x = a.x2 + 1;
	for (size_t i = 0; i < n; i++) {
		const char c = st->text[n - 1 - i];
		const int32_t cw = cell_width(font, c);

		x -= cw;
		if (p->x >= x && p->x < x + cw)
			return c >= '0' && c <= '9' ? right : -1;
		if (c >= '0' && c <= '9')
			right++;
	}
	return -1;
}

void ui_digits_set_color(lv_obj_t *d, uint32_t color)
{
	struct digits *st = lv_obj_get_user_data(d);

	if (st == NULL || st->color == color)
		return;
	st->color = color;
	lv_obj_set_style_text_color(d, lv_color_hex(color), 0);
}
