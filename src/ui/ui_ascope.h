// SPDX-License-Identifier: GPL-3.0-or-later
//
// The audio scope in a window of its own (toolbar Scope(Audio), View > Audio Scope):
// the spectrum and waterfall of the received audio (before AF and MUTE), computed by
// wfba2 (afft.h; the rigs send no audio scope data). One receiver, or MAIN and SUB side
// by side on a two-receiver rig with dual watch on. Its settings in the header: MAIN /
// SUB, SPAN, AVG, REF, RANGE; the strongest tone and its level in each pane.
//

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "app/link.h"
#include "app/prefs.h"

#define UI_ASCOPE_W	640
#define UI_ASCOPE_H	360

//
// Settings: kept by the caller, changed() after a change (to be saved); look: the RF
// scope windows' SET (waveform, colours, max hold, waterfall peak), shared
//

void ui_ascope_settings(struct prefs_ascope *set, const struct prefs_scope *look, void (*changed)(void));

//
// Window
//

bool ui_ascope_open(void);
void ui_ascope_close(void);
bool ui_ascope_is_open(void);
bool ui_ascope_window(uint32_t sdl_window_id);	/* an SDL event's window is this one */
bool ui_ascope_position(int *x, int *y);
bool ui_ascope_size(int *w, int *h);
void ui_ascope_place(int x, int y, int w, int h);	/* w, h 0: the design size */

//
// Every pass of the main loop, after rxtap_pump: the audio in, the window up to date
//

void ui_ascope_update(const struct link_view *v);
