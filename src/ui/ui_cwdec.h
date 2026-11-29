// SPDX-License-Identifier: GPL-3.0-or-later
//
// The CW decoder in a window of its own (toolbar CW > CW Decoder): the received audio
// of MAIN or SUB (libx6100_app addition 36, before AF and MUTE) through the decoder of
// x6100_trx at the rig's CW pitch, in CW and CW-R. The text, the speed, the tone level,
// MAIN / SUB and CLEAR.
//

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "app/link.h"

#define UI_CWDEC_W	560
#define UI_CWDEC_H	300

//
// Window
//

bool ui_cwdec_open(void);
void ui_cwdec_close(void);
bool ui_cwdec_is_open(void);
bool ui_cwdec_window(uint32_t sdl_window_id);	/* an SDL event's window is this one */
bool ui_cwdec_position(int *x, int *y);
bool ui_cwdec_size(int *w, int *h);
void ui_cwdec_place(int x, int y, int w, int h);	/* w, h 0: the design size */

//
// Every pass of the main loop: the audio into the decoder, the window up to date
//

void ui_cwdec_update(const struct link_view *v);
