// SPDX-License-Identifier: GPL-3.0-or-later
//
// The main window, laid out as RS-BA1 v2: menu, toolbar, left button column,
// the two-receiver LCD, band column, FILTER / NOTCH panel, mode row and the
// lower panels. Phase 1: the layout, the connection controls and a read-only
// frequency / mode display; the other controls follow in later phases.
//

#pragma once

#include <lvgl.h>

#include "app/link.h"

#define UI_MAIN_W	1100
#define UI_MAIN_H	760

struct ui_main_events {

	//
	// Connection
	//
	void (*connect_toggle)(void);	/* toolbar Connect */
	void (*connect_set)(void);	/* toolbar Connect Set */
	void (*quit)(void);		/* toolbar Exit, File > Exit */

	//
	// Tuning: MAIN (0) or SUB (1) by steps (dials, mouse wheel); TS; 1Hz on / off
	//
	void (*tune)(int main_sub, int steps);
	void (*step_next)(int main_sub);	/* TS of MAIN (0) or SUB (1) */
	void (*one_hz)(bool on);		/* MAIN's step */

	//
	// Toolbar Scope(MAIN) / Scope(SUB): open or close that scope window
	//
	void (*scope_toggle)(int main_sub);

	//
	// Toolbar Voice / CW Keyer / Set Mode / Memory: their panels
	//
	void (*voice_toggle)(void);
	void (*keyer_toggle)(void);
	void (*setmode_toggle)(void);
	void (*memory_toggle)(void);

	//
	// AF / MUTE changed (wfba2's own level): to be saved
	//
	void (*local_audio_changed)(void);
	void (*meter_changed)(bool arc);	/* Option > Arc meter */
	void (*band_exchange_changed)(bool on);	/* Option > SUB band read */

	//
	// Toolbar CW: the keyer memories M1-M8 (for its drop-down, NULL or "" empty), and the
	// CW decoder window opened or closed
	//
	const char *(*keyer_text)(int i);
	void (*cwdec_toggle)(void);
	void (*ascope_toggle)(void);	/* toolbar Scope(Audio): the audio scope window opened or closed */
	void (*dstar_toggle)(void);	/* View > D-STAR: the D-STAR window opened or closed */
	void (*fdv_toggle)(void);	/* View > FreeDV: the FreeDV window opened or closed (2026-12-24) */
	void (*c4fm_toggle)(void);	/* View > C4FM (2027-01-02) */

	//
	// MP-W (write true) / MP-R: the memo pads, for MAIN (0) or SUB (1), the selected receiver
	//
	void (*memo_pad)(int main_sub, bool write);
};

//
// Window
//

// page: a 1100 x 760 container on the screen; the bars go on the screen itself
void ui_main_create(lv_obj_t *page, const struct ui_main_events *ev);
void ui_main_fit(int32_t w, int32_t h);	/* the screen is w x h: the bars across, the page centred */
void ui_main_update(const struct link_view *v);
void ui_main_set_status(const char *text);
void ui_main_set_profile(const char *label);	/* the saved connection Connect uses: "Disconnected  <label>" */
void ui_main_set_scope_open(int main_sub, bool open);	/* the toolbar tile lit while open */
void ui_main_set_ascope_open(bool open);	/* the Scope(Audio) tile lit */
void ui_main_set_meter_arc(bool arc);			/* the arc meters, else the bars */
void ui_main_my_locator(const char *loc);		/* prefs my_locator, kept: the caller card's distance when the rig has no position */

//
// Input: the mouse wheel at a window position (dy > 0 away from the user);
// true when it tuned a receiver
//

bool ui_main_wheel(int32_t x, int32_t y, int dy);
