// SPDX-License-Identifier: GPL-3.0-or-later
//
// C4FM receive in a window of its own (View > C4FM, 2027-01-02): Yaesu System Fusion decoded
// from the received FM audio of MAIN or SUB (core/c4fm.h), its speech played in place of the
// signal. MAIN / SUB, RECEIVE; sync, mode, bit errors, the call signs, the stations heard.
// TEST TX (app/c4fm_txtest.h): a fixed C4FM signal sent, to see how cleanly the rig does it.
//

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "app/conns.h"
#include "app/link.h"

#define UI_C4FM_W	520
#define UI_C4FM_H	368

//
// Window
//

bool ui_c4fm_open(void);
void ui_c4fm_close(void);
bool ui_c4fm_is_open(void);
bool ui_c4fm_window(uint32_t sdl_window_id);	/* an SDL event's window is this one */
bool ui_c4fm_position(int *x, int *y);
bool ui_c4fm_size(int *w, int *h);
void ui_c4fm_place(int x, int y, int w, int h);	/* w, h 0: the design size */

//
// Every pass of the main loop: the window up to date (c4fm_glue_pass feeds the receiver)
//

void ui_c4fm_update(const struct link_view *v);

//
// REMEMBER FOR THIS RIG: as FreeDV's (ui_fdv.h): RECEIVE and MAIN / SUB as they are, and those
// of another connection taken, with or without the window; off where nothing is kept
//

void ui_c4fm_store(struct conn_c4fm *p);
void ui_c4fm_restore(const struct conn_c4fm *p);
