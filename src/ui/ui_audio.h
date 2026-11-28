// SPDX-License-Identifier: GPL-3.0-or-later
//
// Option > Audio: the RX audio output and the microphone, picked from the SDL devices
// there are and kept in the settings; they apply at the next connect.
//

#pragma once

#include <stdbool.h>

#include <lvgl.h>

#include "app/prefs.h"

void ui_audio_create(lv_obj_t *screen, struct prefs *prefs, void (*changed)(void));
void ui_audio_toggle(void);
bool ui_audio_open(void);
void ui_audio_update(void);		/* the devices in use */
