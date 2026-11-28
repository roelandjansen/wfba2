// SPDX-License-Identifier: GPL-3.0-or-later
//
// The scope windows' SET dialog (RS-BA1's Spectrum Scope Setting), over the scope
// window it was opened from. General: scope during TX and the CENTER type display
// (the rig's), max hold, marker position, waveform type and colours, waterfall speed,
// peak colour level and marker auto-hide (wfba2's settings, saved at once). Fixed
// Edges: the rig's four edges of each edge range, read from it and set.
//

#pragma once

#include <stdbool.h>

#include <lvgl.h>

#include "app/link.h"
#include "app/prefs.h"

// The settings the dialog edits, and what to call after a change (to save them)
void ui_scope_set_init(struct prefs_scope *s, void (*changed)(void));

// SET in a scope window: open the dialog there, or close it
void ui_scope_set_toggle(int main_sub);

// The scope window closes: its dialog goes with it (call before closing the window)
void ui_scope_set_forget(int main_sub);

bool ui_scope_set_open(int main_sub);
void ui_scope_set_update(const struct link_view *v);
