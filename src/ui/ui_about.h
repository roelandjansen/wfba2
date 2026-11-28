// SPDX-License-Identifier: GPL-3.0-or-later
//
// Help > About: the program, its version and the libx6100_app commit, licence, credits.
//

#pragma once

#include <stdbool.h>

#include <lvgl.h>

void ui_about_create(lv_obj_t *screen);
void ui_about_toggle(void);
bool ui_about_open(void);
