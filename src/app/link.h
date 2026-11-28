// SPDX-License-Identifier: GPL-3.0-or-later
//
// The one connection to a radio: a libx6100_app session made from a saved
// connection, its state polled from the UI thread, changes logged.
//

#pragma once

#include <stdbool.h>

#include "app/conns.h"
#include "core/session.h"

struct link_view {

	//
	// Connection
	//
	bool open;		/* a session exists (connecting, connected or ended) */
	bool connected;
	enum session_state state;
	enum session_reason reason;
	char text[128];		/* one line for the status bar */

	//
	// Radio
	//
	struct radio_state radio;
};

//
// Mapping (no side effects; tested)
//

void link_profile(const struct conn *c, const char *rig_dir, struct profile *out);
void link_describe(const struct session_info *info, const char *label, char *out, size_t size);

// The core keeps rx[0] as the selected receiver and rx[1] as the other one (CI-V
// 25 00 / 25 01). For MAIN (0) or SUB (1): its index in radio_state.rx[]
int link_rx_index(const struct radio_state *st, int main_sub);

//
// Lifecycle (UI thread)
//

int link_open(const struct conn *c, const char *rig_dir);
void link_close(void);
bool link_poll(struct link_view *out);	/* true when the connection state changed */
struct session *link_session(void);
