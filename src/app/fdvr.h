// SPDX-License-Identifier: GPL-3.0-or-later
//
// FreeDV Reporter (2026-12-24): the station on qso.freedv.org while FreeDV receive runs.
//
// The protocol is freedv-backend's (FreeDVReporter, BSD-2) against the server at
// bitbucket.org/tmiw/freedv-reporter: socket.io (Engine.IO 4) over a plain websocket,
// ws://qso.freedv.org:80/socket.io/?EIO=4&transport=websocket. wfba2 connects with role
// "report_wo" (a station without a viewer, as ezDV): call sign, grid square, version;
// then freq_change (the receiver's frequency and USB / LSB), tx_report (RADEV1 / RADEV2,
// transmitting) and an rx_report for each call sign decoded with its SNR.
//
// Connected while REPORTER is on, RECEIVE runs and MY CALL and GRID are set; a thread
// of its own does the network, so the UI never waits on it.
//

#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "model/radio_state.h"

//
// The state shown in the FreeDV window
//

enum fdvr_state {
	FDVR_OFF,		// REPORTER off
	FDVR_IDLE,		// on, but waiting for RECEIVE, MY CALL or GRID
	FDVR_CONNECTING,
	FDVR_ON,		// reporting
	FDVR_FAILED,		// no connection or refused; again later
};

struct fdvr_status {
	enum fdvr_state state;
	char note[112];		// one line: what it does or why not
};

//
// Settings (main thread)
//

void fdvr_set_enabled(bool on);
bool fdvr_enabled(void);
void fdvr_set_grid(const char *grid);	// upper-cased letters and digits, at most 8
void fdvr_set_host(const char *host);	// "host" or "host:port", "" the default

//
// Per pass (main thread): FreeDV's state and the rig's frequency to the reporter
//

void fdvr_update(const struct radio_state *st, bool connected);
void fdvr_get(struct fdvr_status *s);

// At exit: disconnects and stops the thread
void fdvr_shutdown(void);
