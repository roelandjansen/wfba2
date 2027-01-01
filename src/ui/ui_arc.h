// SPDX-License-Identifier: GPL-3.0-or-later
//
// The arc meter (Option > Meter): the multi-scale transceiver meter of libx6100_app
// (ui/ui_meter.c, from libx6100 tools/x6100_trx.c draw_vu(), Icom style)
// S / Po, SWR, COMP, ALC on concentric arcs around a pivot
// below the face, white needle with attack / release ballistics and a
// peak-hold marker (vu_update()).
//

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <lvgl.h>

struct ui_arc;

//
// w: face width in pixels (height follows the X6100 face, 296 x 168); the scale labels
// in the Montserrat sizes wfba2 has
//

struct ui_arc *ui_arc_create(lv_obj_t *parent, int32_t w);
int32_t ui_arc_height(int32_t w);
void ui_arc_destroy(struct ui_arc *m);
lv_obj_t *ui_arc_obj(struct ui_arc *m);

// After a change of the window's size or pixels
void ui_arc_refresh(struct ui_arc *m);

//
// Readings, once per frame: RX with the S-meter in dB over S9 (wfview
// calibration, S9 = 0), TX with Po in watts and SWR. full_w: Po full scale.
//

void ui_arc_rx(struct ui_arc *m, bool valid, double db_over_s9);
void ui_arc_tx(struct ui_arc *m, double watts, double swr, double full_w);
void ui_arc_set_full_w(struct ui_arc *m, double full_w);	/* wfba2: for RX as well */
