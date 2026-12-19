// SPDX-License-Identifier: GPL-3.0-or-later
//
// The receiver and transmitter controls of the main window: which rig file
// command each one is, where the core keeps its value (per receiver or once),
// how a press steps it and how the LCD shows it. No LVGL, no session: tested.
//

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "core/rigfile.h"
#include "model/radio_state.h"

enum ctl_id {

	//
	// Per receiver (the left column acts on the selected one)
	//
	CTL_PREAMP,
	CTL_ATT,
	CTL_AGC,
	CTL_NB,
	CTL_NR,
	CTL_IP_PLUS,
	CTL_ANT,
	CTL_RX_ANT,		/* RX-ANT of the antenna in use (core addition 72; IC-7610, 785x, 7760) */
	CTL_RX_IO,		/* RX Antenna (16 53): the IC-785x ANT-RX I/O OFF, A, B (2026-12-12) */
	CTL_RF_GAIN,
	CTL_SQL,
	CTL_AF,
	CTL_MUTE,
	CTL_PBT_INNER,
	CTL_PBT_OUTER,
	CTL_NOTCH,		/* Manual Notch on / off */
	CTL_AUTO_NOTCH,
	CTL_APF,
	CTL_TPF,
	CTL_DIGISEL,
	CTL_VSC,		/* VSC Status (core addition 40): voice squelch control */
	CTL_TONE,		/* Repeater Tone on / off */
	CTL_TSQL,		/* Repeater TSQL on / off */
	CTL_TONE_FREQ,		/* Tone Frequency: tenths of a Hz */
	CTL_TSQL_FREQ,		/* TSQL Frequency: tenths of a Hz */
	CTL_TONE_TYPE,		/* Tone Squelch Type: 0 off, 1 TONE, 2 TSQL, 3 DTCS, ... */
	CTL_DTCS,		/* DTCS Code/Polarity: polarity * 1000 + code */

	//
	// Once for the rig
	//
	CTL_NOTCH_POS,
	CTL_RF_POWER,
	CTL_CW_PITCH,
	CTL_TUNER,
	CTL_MONI,
	CTL_BKIN,
	CTL_COMP,
	CTL_TBW,
	CTL_DUAL_W,
	CTL_SPLIT,
	CTL_XFC,
	CTL_RIT,
	CTL_DTX,
	CTL_RIT_HZ,
	CTL_SELECT,		/* VFO Main/Sub Band: 0 MAIN, 1 SUB */
	CTL_MIC_GAIN,
	CTL_KEY_SPEED,		/* WPM */

	//
	// Set Mode levels (0-255): per receiver, then once for the rig
	//
	CTL_NR_LEVEL,
	CTL_NB_LEVEL,
	CTL_APF_LEVEL,
	CTL_DIGISEL_SHIFT,
	CTL_FILTER_SHAPE,	/* 0 sharp, 1 soft */
	CTL_COMP_LEVEL,
	CTL_MONI_GAIN,
	CTL_VOX_GAIN,
	CTL_ANTI_VOX,

	CTL_COUNT
};

enum ctl_style {
	CTL_SWITCH,		/* 0 / 1 */
	CTL_CYCLE,		/* through a list of values */
	CTL_LEVEL,		/* 0-255, a slider */
	CTL_VALUE		/* any value: CW pitch in Hz, RIT in Hz */
};

//
// Table
//

const char *ctl_type(enum ctl_id id);		/* the rig file command */
enum ctl_style ctl_style(enum ctl_id id);
bool ctl_per_receiver(enum ctl_id id);

//
// State: the value of a control for receiver rx (0 MAIN, 1 SUB; ignored for the
// ones kept once). Per-receiver values fall back to the single field on a rig that
// has not answered per receiver yet
//

bool ctl_get(const struct radio_state *st, enum ctl_id id, int rx, int *value);

// The value a press sets: the switch flipped, or the next in its cycle (ATT the rig's
// steps of 6 dB up to 18, as the IC-7610 key; P.AMP the rig's preamps). false: none
bool ctl_next(const struct radio_state *st, const struct rig_def *def, enum ctl_id id, int rx, int *next);
// The same with the receiver's frequency (0 not known): ATT and P.AMP only the steps the rig
// takes on that band (libx6100_app addition 81: IC-7110 10 dB and one preamp on V / UHF)
bool ctl_next_at(const struct radio_state *st, const struct rig_def *def, enum ctl_id id, int rx, uint64_t hz,
	int *next);

//
// LCD text
//

void ctl_att_text(int db, char *out, size_t size);		/* "ATT", "ATT-12" */
void ctl_preamp_text(int n, char *out, size_t size);		/* "P.AMP", "P.AMP1" */
void ctl_agc_text(int agc, char *out, size_t size);		/* "AGC-FAST", "AGC-MID", "AGC-SLOW" */
void ctl_bw_text(int hz, char *out, size_t size);		/* "BW 2.4k", "BW 500" */
void ctl_shift_text(int inner, int outer, char *out, size_t size);	/* "SFT     0", "SFT  +150" */
void ctl_tbw_text(int tbw, char *out, size_t size);		/* "TBW WIDE", "TBW MID", "TBW NAR" */

//
// TONE: the repeater tone function of a receiver (0 OFF, 1 TONE, 2 TSQL; -1 not read
// yet), the next one a press of TONE picks, and the CTCSS tones in tenths of a Hz
//

int ctl_tone_func(const struct radio_state *st, int rx);
int ctl_tone_func_next(int func);				/* OFF -> TONE -> TSQL -> OFF */
size_t ctl_ctcss_count(void);
int ctl_ctcss(size_t i);					/* 0 -> 670 (67.0 Hz) */
int ctl_ctcss_step(int tenths, int steps);			/* the tone steps away, clamped */
void ctl_tone_text(int tenths, char *out, size_t size);		/* "88.5 Hz" */

//
// TON/DSQ on rigs with Tone Squelch Type (IC-705, IC-9700): its name ("TONE", "TSQL",
// "DTCS", "DTCS(T)", ...; "" off), the next a press picks (OFF -> TONE -> TSQL -> DTCS ->
// OFF), the DTCS code (polarity * 1000 + code) stepped through the 104 codes with its
// polarity kept, and as text ("023 NN": TX, RX normal / reverse)
//

const char *ctl_tone_type_name(int type);
int ctl_tone_type_next(int type);
int ctl_dtcs_step(int value, int steps);
int ctl_dtcs_polarity_next(int value);			/* NN -> NR -> RN -> RR -> NN */
void ctl_dtcs_text(int value, char *out, size_t size);

//
// Modes and bands: the mode a MODE key picks from the one in use (SSB toggles LSB /
// USB, starting by the band; CW, RTTY, PSK toggle their -R), the band a BAND key
// recalls
//

const char *ctl_mode_key(const char *key, const char *current, uint64_t hz);
const char *ctl_mode_key_of(const char *mode);			/* "CW-R" -> "CW", the key lit; NULL none */
int ctl_mode_num(const struct rig_def *def, const char *name);	/* -1 none */
const char *ctl_mode_name(const struct rig_def *def, int reg);	/* "USB"; "" none */
int ctl_next_filter(int filter);				/* 1 -> 2 -> 3 -> 1 */
uint64_t ctl_band_default(const char *key);			/* "7" -> 7074000, 0 none */

// The BAND keys of a rig, from its rig file's bands (no rig: 1.8 to 50), in order; their count
size_t ctl_band_keys(const struct rig_def *def, const char **keys, size_t max);
