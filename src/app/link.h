// SPDX-License-Identifier: GPL-3.0-or-later
//
// The one connection to a radio: a libx6100_app session made from a saved
// connection, its state polled from the UI thread, changes logged. RX audio
// plays through SDL; the disconnect runs in the background so the window
// never waits for it.
//

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "app/conns.h"
#include "core/session.h"

struct link_view {

	//
	// Connection
	//
	bool open;		/* a session exists (connecting, connected or ended) */
	bool connected;
	bool closing;		/* a disconnect is still running in the background */
	bool audio;		/* RX audio playing */
	enum session_state state;
	enum session_reason reason;
	char text[128];		/* one line for the status bar */

	//
	// Radio
	//
	struct radio_state radio;
	uint32_t step_hz;
};

//
// Mapping (no side effects; tested)
//

void link_profile(const struct conn *c, const char *rig_dir, uint32_t dev_rate, struct profile *out);
void link_describe(const struct session_info *info, const char *label, char *out, size_t size);

// The core keeps rx[0] as the selected receiver and rx[1] as the other one (CI-V
// 25 00 / 25 01). For MAIN (0) or SUB (1): its index in radio_state.rx[]
int link_rx_index(const struct radio_state *st, int main_sub);

//
// Lifecycle (UI thread)
//

int link_open(const struct conn *c, const char *rig_dir, bool audio);
void link_close(void);		/* returns at once; the disconnect finishes in the background */
void link_wait(void);		/* until a background disconnect has finished */
bool link_poll(struct link_view *out);	/* true when the connection state changed */
struct session *link_session(void);

//
// Tuning (UI thread): MAIN (0) or SUB (1), by steps of the tuning step or to a frequency
//

int link_tune(int main_sub, int steps);
int link_set_freq(int main_sub, uint64_t hz);
void link_set_step(uint32_t hz);
uint32_t link_get_step(void);
