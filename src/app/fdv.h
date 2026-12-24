// SPDX-License-Identifier: GPL-3.0-or-later
//
// FreeDV receive (2026-12-24): RADE, FreeDV's neural speech codec (rade_c), decoding the
// received audio of MAIN or SUB. The main loop hands each pass's samples (rxtap) to a worker
// thread: down to 8 kHz, the RADE receiver, the FARGAN vocoder, bandwidth expansion to
// 48 kHz, played on its own SDL output on the device of Option > Audio. While it runs that
// receiver's own audio is muted (link): the decoded speech is heard, silence without sync.
// Built without RADE (make RADE=0): fdv_available() false, the rest does nothing.
//

#pragma once

#include <stdbool.h>
#include <stdint.h>

//
// Receive state, for the FreeDV window
//

struct fdv_status {
	bool running;
	int rx;				/* 0 MAIN, 1 SUB */
	bool v2;			/* RADE V2, else V1 */
	bool sync;			/* the modem in sync: speech is decoded */
	float snr_db;			/* SNR in 3 kHz while in sync */
	float foff_hz;			/* frequency offset while in sync */
	int mistune;			/* V2: -1 tune lower, +1 tune higher, 0 within range */
	uint32_t eoo;			/* ends of over seen */
	uint32_t frames;		/* 10 ms speech frames decoded */
	char callsign[16];		/* the last call sign decoded (FreeDV reliable text), "" none yet */
	uint32_t calls;			/* call signs decoded */
	bool tx_armed;			/* TX RADE on: TRANSMIT sends RADE (2026-12-24) */
	bool tx;			/* transmitting RADE now (until the end of over is out) */
	char note_tx[64];		/* why RADE transmit does not run, or "" */
	char note[64];			/* why it does not run, or "" */
};

bool fdv_available(void);
int fdv_start(int rx, bool v2);		/* 0, or -1 (fdv_status note says why) */
void fdv_stop(void);
void fdv_feed(void);			/* each main loop pass, after rxtap_pump */
void fdv_get(struct fdv_status *out);
void fdv_shutdown(void);		/* at exit */

//
// Transmit (2026-12-24): with TX RADE armed, TRANSMIT keys the rig and sends RADE made from
// the microphone (libx6100_app addition 89: the modem audio in place of the mic) with the
// call sign in FreeDV's reliable text; off, the end-of-over frame goes out, then PTT drops.
// Uses the receiver's RADE context (rade_c has one): receiving must be on
//

void fdv_tx_arm(bool on);
bool fdv_tx_armed(void);
int fdv_tx_key(bool on);		/* TRANSMIT: 0, or -1 (fdv_status note_tx says why) */
void fdv_set_callsign(const char *call);	/* the call sign sent, "" none */
const char *fdv_callsign(void);
