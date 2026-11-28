// SPDX-License-Identifier: GPL-3.0-or-later
//
// Connect Set dialog: the libx6100_app connect page on the desktop. Saved
// connections (up to 16) to pick from, the form, Connect / Save / Delete.
//

#pragma once

#include <lvgl.h>

#include "app/conns.h"

struct ui_connect_events {
	void (*connect)(const struct conn *c);	/* the form, already stored as the values in use */
	void (*closed)(void);
};

//
// Dialog
//

void ui_connect_open(lv_obj_t *screen, struct conn_store *st, const char *path, const struct ui_connect_events *ev);
void ui_connect_close(void);
bool ui_connect_is_open(void);

//
// Form helpers (tested without LVGL through conns; exposed for the shot mode)
//

int ui_connect_rx_codec_index(uint8_t codec);
int ui_connect_tx_codec_index(uint8_t codec);
int ui_connect_rate_index(uint32_t rate);
