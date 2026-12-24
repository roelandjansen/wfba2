// SPDX-License-Identifier: GPL-3.0-or-later
//
// fakerig: a fake Icom LAN radio for testing wfba2 (and any RS-BA1 / wfview UDP
// client) without hardware. One client at a time.
//
// The CI-V side is driven by a wfview .rig file (IC-785x, IC-7760, ...): every
// command the file defines is answered. Sets are stored and acknowledged (FB),
// gets return the stored value or a default. Frequency, mode, the VFO actions,
// meters, transmit and the scope (both receivers) are modelled; RX audio is
// noise with a tone per receiver, in PCM16, PCM8 or u-law as Icom radios send.
//

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#define FAKERIG_STREAMS		3	/* control, CI-V, audio */

struct fakerig_opts {

	//
	// Rig
	//
	const char *rig_path;	/* a .rig file */

	//
	// Network: the control port; CI-V and audio use the next two (0 = any free ports)
	//
	const char *bind_addr;	/* NULL = 127.0.0.1 */
	uint16_t port;

	//
	// Login: NULL = any username / password is accepted
	//
	const char *user;
	const char *pass;

	//
	// Logging to stderr; trace: every CI-V command received, in hex
	//
	bool verbose;
	bool trace;
};

struct fakerig_stats {

	//
	// Connection
	//
	bool client;		/* a client is logged in */
	bool standby;		/* switched off by CI-V (18 00), until 18 01 */
	bool civ_open;
	bool audio_open;
	uint8_t rx_codec;
	uint32_t rx_rate;

	//
	// Traffic
	//
	uint32_t logins;
	uint32_t logins_refused;
	uint32_t civ_frames_in;
	uint32_t civ_unknown;
	uint32_t scope_rows_sent;
	uint32_t audio_packets_sent;
	uint32_t audio_bytes_in;

	//
	// Rig state (receiver 0 = MAIN, 1 = SUB)
	//
	uint64_t freq_hz[2];
	int mode_reg[2];
	int selected;
	bool dual_watch;
	bool transmit;

	//
	// Scope (receiver 0 = MAIN, 1 = SUB): REF in tenths of a dB
	//
	bool scope_on;
	bool scope_dual;
	int scope_rx;
	int scope_ref[2];
	bool scope_hold[2];
	int scope_mode[2];
};

struct fakerig;

//
// Lifecycle
//

int fakerig_open(struct fakerig **out, const struct fakerig_opts *o, char *err, size_t err_size);
void fakerig_close(struct fakerig *f);
uint16_t fakerig_port(const struct fakerig *f, int stream);
const char *fakerig_model(const struct fakerig *f);

// One pass: wait up to timeout_ms for packets, handle them, run the timers
void fakerig_step(struct fakerig *f, int timeout_ms);

//
// The rig's own controls (any thread): as if turned on the radio. A change of
// the selected receiver is sent out as CI-V transceive
//

void fakerig_set_freq(struct fakerig *f, int receiver, uint64_t hz);
void fakerig_set_mode(struct fakerig *f, int receiver, int mode_reg);
void fakerig_set_transmit(struct fakerig *f, bool on);
void fakerig_set_scope_tx_zero(struct fakerig *f, bool on);	/* zero scope rows while keyed (IC-7110) */
void fakerig_set_scope_gap(struct fakerig *f, int pct);	/* scope rows: the last pct % zero */
void fakerig_select(struct fakerig *f, int receiver);	/* MAIN / SUB button: not sent, clients poll it */
void fakerig_get_stats(struct fakerig *f, struct fakerig_stats *out);
void fakerig_print_values(struct fakerig *f, FILE *out);	/* every stored value: "TYPE [MAIN|SUB]: hex" */

// A stored value of TYPE (rx 0 MAIN, 1 SUB, -1 for the rig): its bytes, at most size
// of them (len: how many), false if none
bool fakerig_value(struct fakerig *f, const char *type, int rx, uint8_t *out, size_t size, size_t *len);

// A value set as the rig's own (its front panel): TYPE a rig file command name, rx -1 for
// the rig, else the receiver
void fakerig_set_value(struct fakerig *f, const char *type, int rx, const uint8_t *d, size_t len);

// Dual watch as from the front panel (on a band group rig off is MAIN alone)
void fakerig_set_dual_watch(struct fakerig *f, bool on);
// An IC-9700's DV gateway, as from its menu: 0 off, 1 terminal mode (some commands answer
// FA, no scope), 2 access point mode (every command FA). Other rigs: not used
void fakerig_set_gateway(struct fakerig *f, int mode);

// A D-STAR station heard (libx6100_app addition 69): the 36-character call sign block of
// 20 00 (caller 8, note 4, UR, R1, R2 8 each), its message (20), and whether it is still
// being received (20 02 bit 0)
void fakerig_set_dv_heard(struct fakerig *f, const char *calls, const char *msg, bool busy);
int fakerig_play_wav(struct fakerig *f, int receiver, const char *path);	/* 16-bit mono WAV once as its audio */
int fakerig_tx_record(struct fakerig *f, const char *path);	/* TX audio to a WAV; NULL ends it */

// A memory channel (1-101): its frequency and name, false if empty
bool fakerig_memory(struct fakerig *f, int channel, uint64_t *hz, char *name, size_t size);

// A scope fixed edge (range 1.., edge 1-4): false if none
bool fakerig_fixed_edge(struct fakerig *f, int range, int edge, uint64_t *low, uint64_t *high);

// Test hook: CI-V bytes as a client sends them (FE FE ... FD, one or more frames) handled
// at once, the rig's answers into out (at most max bytes) instead of onto the network;
// how many bytes it answered. No client needs to be logged in
size_t fakerig_civ_exchange(struct fakerig *f, const uint8_t *in, size_t n, uint8_t *out, size_t max);
