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
	void (*connect_toggle)(void);	/* toolbar Connect */
	void (*connect_set)(void);	/* toolbar Connect Set */
	void (*quit)(void);		/* toolbar Exit, File > Exit */
};

//
// Window
//

void ui_main_create(lv_obj_t *screen, const struct ui_main_events *ev);
void ui_main_update(const struct link_view *v);
void ui_main_set_status(const char *text);
