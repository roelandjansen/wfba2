// SPDX-License-Identifier: GPL-3.0-or-later
//
// FreeDV receive in a window of its own (View > FreeDV, 2026-12-24): RADE decoding the
// received audio of MAIN or SUB (app/fdv), its speech played in place of the modem tones.
// MAIN / SUB, V1 / V2, ON; sync, SNR, frequency offset, a tuning hint, ends of over.
//

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "app/link.h"
#include "app/prefs.h"

#define UI_FDV_W	520
#define UI_FDV_H	184	/* + the call sign line, + REPORTER and GRID (2026-12-24) */

//
// Window
//

bool ui_fdv_open(void);
void ui_fdv_close(void);
bool ui_fdv_is_open(void);
bool ui_fdv_window(uint32_t sdl_window_id);	/* an SDL event's window is this one */
bool ui_fdv_position(int *x, int *y);
bool ui_fdv_size(int *w, int *h);
void ui_fdv_place(int x, int y, int w, int h);	/* w, h 0: the design size */

// The station's locator (prefs my_locator): GRID edits it in place, FreeDV Reporter sends it
void ui_fdv_my_locator(char *loc, size_t n);

//
// Every pass of the main loop: the window up to date (fdv_feed feeds the receiver)
//

void ui_fdv_update(const struct link_view *v);

//
// REMEMBER SETTINGS (2026-12-25): the settings into the prefs before FreeDV is shut down at
// exit, and out of them at start (RECEIVE and TX RADE too, with or without the window)
//

void ui_fdv_store(struct prefs_fdv *p);
void ui_fdv_restore(const struct prefs_fdv *p);
