// SPDX-License-Identifier: GPL-3.0-or-later
//
// The D-STAR window (View > D-STAR): what the rig transmits with, as its DV screen shows
// it (MY, UR, R1, R2 in fixed cells, the TX message, the route they make), and the routes
// to set from the local repeater the rig has in R1: LOCAL CQ, GW CQ, ECHO, INFO, UNLINK,
// a reflector (LINK), another repeater (ROUTE), a call (CALL). The reflectors, repeaters
// and calls the rig or wfba2 used are offered again (the D-STAR book, wfba2.conf). The
// key of the route in use is lit. IC-9700 / 705 / 905 (libx6100_app additions 63, 64).
//

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "core/dv.h"
#include "app/link.h"

#define UI_DSTAR_W	560
#define UI_DSTAR_H	758	/* 330 + the receive panel with GPS (2026-12-11) + R1 REPEATER (2026-12-16) + RX history (2026-12-23) */

//
// Window
//

bool ui_dstar_open(void);
void ui_dstar_close(void);
bool ui_dstar_is_open(void);
bool ui_dstar_window(uint32_t sdl_window_id);	/* an SDL event's window is this one */
bool ui_dstar_position(int *x, int *y);
bool ui_dstar_size(int *w, int *h);
void ui_dstar_place(int x, int y, int w, int h);	/* w, h 0: the design size */

//
// The book the lists come from (kept by the caller, in wfba2.conf), changed: stored
//

void ui_dstar_book(struct dv_book *book, struct dv_access_book *acc, void (*changed)(void));

// The station's locator (prefs my_locator), for distances when the rig gives no position
void ui_dstar_my_locator(const char *loc);

//
// Every pass of the main loop: the book learns from what the rig transmits with, the
// window up to date
//

void ui_dstar_update(const struct link_view *v);
