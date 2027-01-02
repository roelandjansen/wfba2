// SPDX-License-Identifier: GPL-3.0-or-later
//
// The one connection to a radio: a libx6100_app session made from a saved
// connection, its state polled from the UI thread, changes logged. RX audio
// plays through SDL; the disconnect runs in the background so the window
// never waits for it.
//

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "app/conns.h"
#include "core/dv.h"
#include "core/dv_access.h"
#include "app/controls.h"
#include "core/session.h"
#include "platform/native/audio_sdl.h"

struct link_view {

	//
	// Connection
	//
	bool open;		/* a session exists (connecting, connected or ended) */
	bool connected;
	bool closing;		/* a disconnect is still running in the background */
	bool audio;		/* RX audio playing */
	bool capture;		/* TX audio from the capture device */
	enum session_state state;
	enum session_reason reason;
	char text[128];		/* one line for the status bar */

	//
	// Radio
	//
	struct radio_state radio;
	uint32_t step_hz[2];		/* the tuning step of MAIN / SUB */

	//
	// TX (phase 5)
	//
	bool tx_available;	/* the radio takes TX audio from us */
	bool tx_refused;	/* another client holds TX */
	bool ptt;
	int ptt_remaining_s;	/* until the PTT time-out, 0 none */
	float tx_peak;		/* TX audio level, 0-1 */
	char tx_notice[64];	/* the core's last TX notice (a refused PTT, a time-out) */
	char ctl_note[96];	/* the last command the core refused (2026-12-12: a memory write the rig file lacked) */
	uint32_t ctl_notes;	/* counts them */

	//
	// Network, as wfview's status line (libx6100_app addition 37)
	//
	int rx_latency_ms;	/* the RX audio buffered now, 0 unknown */
	int rtt_ms;		/* ping round trip, smoothed; -1 unknown */
	uint32_t packets_sent;	/* tracked packets sent, all streams */
	uint32_t packets_lost;	/* of those, asked for again by the radio */

	//
	// D-STAR access repeater the rig sits on (core addition 79: MAIN selected in DV, R1 a
	// repeater, DUP- / DUP+ with its offset), for the book; not while a pick is on its way
	//
	bool dv_acc_valid;
	struct dv_access dv_acc;
};

//
// Mapping (no side effects; tested)
//

void link_profile(const struct conn *c, const char *rig_dir, uint32_t dev_rate, uint32_t cap_rate,
		struct profile *out);
void link_describe(const struct session_info *info, const char *label, char *out, size_t size);

// The core keeps rx[0] as the selected receiver and rx[1] as the other one (CI-V
// 25 00 / 25 01). For MAIN (0) or SUB (1): its index in radio_state.rx[]
int link_rx_index(const struct radio_state *st, int main_sub);

//
// Lifecycle (UI thread)
//

int link_open(const struct conn *c, const char *rig_dir, bool audio);

//
// Audio devices (Option > Audio): the SDL names the next connect opens ("" the default),
// the names there are now, the one in use (NULL: none open)
//

void link_set_audio_devices(const char *out, const char *in);
size_t link_audio_devices(bool capture, char names[][AUDIO_SDL_NAME_MAX], size_t max);
const char *link_audio_opened(bool capture);

//
// AF and MUTE of the gain panels: wfba2's own level per receiver (MAIN the left channel,
// SUB the right), not the rig's AF gain. Kept here, applied at once and at a connect
//

void link_set_local_af(int main_sub, int level);		/* 0-255 */
void link_set_local_mute(int main_sub, bool on);
void link_set_fdv_mute(int main_sub, bool on);	/* FreeDV receive: the receiver's audio muted */
void link_set_c4fm_mute(int main_sub, bool on);	// C4FM decoding: the same, of its own
int link_local_af(int main_sub);
bool link_local_mute(int main_sub);

// The IC-9700's SUB band read (band exchange), kept for the next connect and applied now
void link_set_band_exchange(bool on);
bool link_band_exchange(void);

// --trace: every CI-V frame sent and received, in hex on stderr
void link_set_trace(bool on);

// Toolbar Remote: the rig on / to standby (CI-V 18; core addition 38: the rig layer starts afresh
// after off). link_has_power: the rig file has Power Control (not the X6100)
int link_power(bool on);
bool link_has_power(void);
void link_close(void);		/* returns at once; the disconnect finishes in the background */
void link_wait(void);		/* until a background disconnect has finished */
bool link_poll(struct link_view *out);	/* true when the connection state changed */
struct session *link_session(void);

//
// Tuning (UI thread): MAIN (0) or SUB (1), by steps of the tuning step or to a frequency
//

int link_tune(int main_sub, int steps);
int link_set_freq(int main_sub, uint64_t hz);

// The frequency of MAIN (0) or SUB (1) up or down by delta_hz (a click on a digit)
int link_freq_add(int main_sub, int64_t delta_hz);
// The tuning step of MAIN (0) or SUB (1): its dial, the scope click; wfba2's, not the rig's
void link_set_step(int main_sub, uint32_t hz);
uint32_t link_get_step(int main_sub);

//
// Scope (UI thread), for MAIN (0) or SUB (1): the scope receiver byte is the
// absolute receiver, as are radio_state.rx[].scope and the scope rows
//

bool link_scope_row(int main_sub, struct radio_scope_row *out);
int link_scope_set(int main_sub, const char *type, int value);	/* "Scope Mode", "Scope Hold", ... */
int link_scope_span(int main_sub, int dir);	/* the next wider (dir > 0) / narrower rig span */
int link_scope_span_round(int main_sub);		/* the next wider span, the narrowest after the widest */
int link_scope_edge_step(int main_sub, int dir);	/* the fixed edge 1-4 one up / down, round */

// Which scope windows are open: one gives a single scope on that receiver, both the
// dual scope; sent now and again on every connect
void link_scope_windows(bool main_open, bool sub_open);

// The span after half_span_hz in the rig's spans (sorted or not), dir > 0 wider; 0 none
uint32_t link_next_span(const struct rig_def *def, uint32_t half_span_hz, int dir);

//
// Controls (UI thread), for MAIN (0) or SUB (1); a control kept once ignores it.
// Refused (not connected, not in the rig file, out of range): nothing happens
//

int link_control_press(enum ctl_id id, int main_sub);		/* flip a switch, step a cycle */
int link_control_set(enum ctl_id id, int main_sub, int value);	/* a slider, a value */
int link_swap_main_sub(void);	/* CHANGE: the rig's swap, SQL / RF gain crossed, AF / MUTE swapped */
int link_command(const char *type);				/* M=S, CHANGE: no value */
int link_mode_key(int main_sub, const char *key);		/* "SSB", "CW", ... */

// A receiver to a rig file mode by its name ("USB", "CW-R", ...), data and filter
int link_set_mode_name(int main_sub, const char *name, int data, int filter);
int link_filter_next(int main_sub);				/* FIL1 -> FIL2 -> FIL3 */
int link_band_key(int main_sub, const char *key);		/* "7": last frequency there, else FT8 */
int link_band_regs_read(const char *key);	/* the band's registers 1-3 asked; its BSR code, -1 none */
int link_band_regs(int bsr, struct radio_band_stack out[3]);	/* as answered (valid ones), how many */
int link_band_reg_go(int main_sub, const struct radio_band_stack *b);	/* to its frequency and mode */
int link_rit_tune(int steps);					/* 10 Hz a step; -1 with RIT and dTX off */
int link_tone_press(int main_sub);				/* TONE: OFF -> TONE -> TSQL -> OFF */
int link_tone_step(enum ctl_id id, int main_sub, int steps);	/* CTL_TONE_FREQ / CTL_TSQL_FREQ: the next CTCSS tone */
bool link_has(enum ctl_id id);					/* the rig file has the control's command */
bool link_rx_io(void);	/* ANT-RX I/O OFF / A / B (IC-785x): the ANT long press steps it */
int link_dstar(void);	/* the rig in use has D-STAR: 1, not: 0, no rig known: -1 */
bool link_has_command(const char *type);		/* the rig file has it, settable */
bool link_can_read(const char *type);		/* the rig file has it, readable */
bool link_one_scope(void);				/* connected rig with one scope, MAIN or SUB */
bool link_def_one_scope(const struct rig_def *def);	/* that rig file: IC-9700, IC-7110 */
bool link_att_na(int main_sub);			/* no attenuator on this receiver's band (IC-705 above 4 m) */
int link_scope_on(void);				/* one scope rig: the receiver the scope shows, -1 else */
int link_dtcs_step(int main_sub, int steps);			/* the next / previous DTCS code; 0: the polarity */
int link_split_tx(uint64_t hz);		/* the split TX frequency (the other receiver, or VFO B), split on */
int link_dup_offset(uint64_t hz);	/* the duplex offset of the selected band (Send Freq Offset) */

//
// TX (UI thread). PTT is refused without a TX path (no capture device, the radio
// gives TX to another client) and released by the core on its time-out, or when
// link_poll stops sending the heartbeat
//

int link_ptt(bool on);
bool link_ptt_state(void);	/* PTT as the session last reported it */
int link_ptt_toggle(void);
int link_atu_tune(void);			/* TUNE */
const char *link_tx_inhibited(void);	/* addition 86: "WFM" / "AIRBAND" where the rig cannot transmit, else NULL */
void link_set_tx_level(int percent);		/* LAN TX level, 100-400 % */
int link_get_tx_level(void);
void link_set_rx_gain(unsigned int pct);	/* RX gain after AF, 100-1600 %, live (2026-12-12) */
unsigned int link_get_rx_gain(void);
void link_set_test_tone(bool on);		/* 1 kHz in place of the microphone */
bool link_get_test_tone(void);

//
// CW keyer and voice memories (UI thread)
//

int link_send_cw(const char *text);	/* keyed by the rig, 30 characters a frame */
int link_stop_cw(void);
int link_voice(int memory);		/* play T1-T8, 0 stops */

//
// Memory channels (UI thread): the rig file's range, the channels as last read, and
// the operations on one (the rig selects it first). Write stores the selected
// receiver's VFO; the channel is read again after a write or clear
//

bool link_memory_range(int *first, int *count);
void link_memory_read_all(void);			/* a few a poll, from the first */
int link_memory_read(int channel);
bool link_memory_get(int channel, struct radio_memory *out);
uint32_t link_memory_seq(void);			/* changes when a channel was read */
int link_memory_select(int channel);
int link_memory_write(int channel);
int link_memory_recall(int channel);
int link_memory_clear(int channel);
// A channel written with another's bytes as read (libx6100_app addition 68); raw NULL: cleared
int link_memory_write_raw(int channel, const uint8_t *raw, size_t len);
// A channel's name (libx6100_app addition 83; the channel read and not empty), and how
// long a name can be on this rig (0: no names)
int link_memory_name(int channel, const char *name);
int link_memory_name_len(void);
// A channel edited in place (libx6100_app addition 84; struct radio_mem_edit): an empty one
// made, the rest of an existing one kept
int link_memory_edit(int channel, const struct radio_mem_edit *e);
int link_memory_group_step(int dir);		/* addition 60: GROUP down (-1) / up (+1); the channels read again */
int link_memory_groups(void);			/* the rig's memory groups (MemGroups), 0 none */

// D-STAR (libx6100_app additions 63, 64): a route (core/dv.h) from the local repeater the
// rig has in R1, set as UR / R1 / R2. 0, -1 not connected or no repeater in R1 yet, -2 the
// target does not fit (a call, "PI1ALK B", "REF030 C"), else the core's error
int link_dv_route(enum dv_route kind, const char *target);

// An access repeater picked (core addition 79, as the app and x6100_trx): VFO Mode (07,
// DR left) now, then from link_poll after 400 ms MAIN's frequency, DV, duplex and offset,
// and R1 / R2 with the route in use kept (Local CQ when none). -1 not connected or no DV
// TX Call, -2 SUB selected (07 and the frequency would go there)
int link_dv_access(const struct dv_access *a);

//
// Scope fixed edges (UI thread): the rig file's edge ranges (1..count, their ends in
// Hz), four edges each; read one from the rig, set one (read back), the last read
//

int link_edge_ranges(void);
bool link_edge_range_hz(int range, uint64_t *low, uint64_t *high);
int link_fixed_edge_read(int range, int edge);
int link_fixed_edge_set(int range, int edge, uint64_t low_hz, uint64_t high_hz);
bool link_fixed_edge_get(int range, int edge, struct radio_scope_edge *out);
uint32_t link_fixed_edge_seq(void);
