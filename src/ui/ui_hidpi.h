// SPDX-License-Identifier: GPL-3.0-or-later
//
// A window drawn at its own pixels (2027-01-01): a Retina screen, a scaled desktop or a
// window made larger has more pixels than the display has points. The layout stays in
// points; text, lines, boxes and the scopes are drawn for every pixel
//

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <SDL.h>
#include <lvgl.h>

//
// Displays (ui_sdl.c)
//

// The display is shown on pw x ph pixels, kx and ky of them to a point (both above 1).
// False (too little memory, more than the renderer's textures hold): drawn as before, in points
bool ui_hidpi_on(lv_display_t *disp, SDL_Renderer *r, int pw, int ph, double kx, double ky);
void ui_hidpi_off(lv_display_t *disp);
bool ui_hidpi_active(lv_display_t *disp);

// The window shown again, nothing drawn (it was covered)
void ui_hidpi_present(lv_display_t *disp);

//
// A canvas with a second picture of its own in pixels, shown in place of its own. A canvas
// without one is enlarged
//

struct ui_hidpi_pic {
	lv_draw_buf_t *buf;	/* XRGB8888; NULL: none, the display is drawn in points */
	uint32_t *px;
	int w;
	int h;
	double k;		/* pixels to a point */
	const void *of;		/* the canvas's own picture */
};

// The picture for the canvas as its display is drawn now; *fresh: a new one, empty. False: none
bool ui_hidpi_pic(struct ui_hidpi_pic *p, lv_obj_t *canvas, bool *fresh);
void ui_hidpi_pic_free(struct ui_hidpi_pic *p);

// A layer to draw on the picture with lv_draw_*, in pixels; then lv_canvas_finish_layer
void ui_hidpi_pic_layer(const struct ui_hidpi_pic *p, lv_layer_t *layer);

// A font of the base font's shapes, k times its size
struct ui_hidpi_font {
	lv_font_t font;
	const lv_font_t *base;
	double k;
};

void ui_hidpi_font(struct ui_hidpi_font *f, const lv_font_t *base, double k);
