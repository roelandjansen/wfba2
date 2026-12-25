// SPDX-License-Identifier: GPL-3.0-or-later
//
// wfba2's own settings, apart from the connections: the CW keyer memories, the scope
// windows' look (their SET dialog), the window positions and which scope windows were
// open. One key=value file, written atomically.
//

#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "core/dv.h"
#include "core/dv_access.h"
#include "app/memopad.h"

#define PREFS_KEYER_N		8
#define PREFS_KEYER_LEN		71	/* 70 characters */
#define PREFS_AUDIO_LEN		128	/* an SDL device name, as AUDIO_SDL_NAME_MAX */

enum prefs_window {
	PREFS_WIN_MAIN,
	PREFS_WIN_SCOPE_MAIN,
	PREFS_WIN_SCOPE_SUB,
	PREFS_WIN_CWDEC,	/* the CW decoder window */
	PREFS_WIN_ASCOPE,	/* the audio scope window */
	PREFS_WIN_DSTAR,	/* the D-STAR window */
	PREFS_WIN_MEMORY,	/* the Memory window (2026-12-22: was a panel in the main window) */
	PREFS_WIN_FDV,		/* the FreeDV window (2026-12-24) */
	PREFS_WIN_COUNT
};

struct prefs_win {
	bool valid;
	int x;
	int y;
	bool open;		/* scope windows: open at the end of the last run */
	int w;			/* the window's size (it scales the design size); 0 the design size */
	int h;
};

//
// The scope windows' own settings (the SET dialog's General tab, as RS-BA1; both
// windows share them). Colours are 0xRRGGBB
//

enum prefs_waveform {
	PREFS_WAVE_FILL,
	PREFS_WAVE_LINE,
	PREFS_WAVE_FILL_LINE
};

enum prefs_max_hold {
	PREFS_HOLD_OFF,
	PREFS_HOLD_10S,		/* a peak goes after 10 s */
	PREFS_HOLD_ON
};

enum prefs_marker {
	PREFS_MARKER_FILTER,	/* FIX / SCROLL: the marker at the filter centre */
	PREFS_MARKER_CARRIER	/* at the carrier point */
};

enum prefs_speed {
	PREFS_SPEED_SLOW,	/* a waterfall line every fourth row */
	PREFS_SPEED_MID,	/* every second row */
	PREFS_SPEED_FAST	/* every row */
};

struct prefs_scope {
	enum prefs_waveform waveform;
	unsigned int color_fill;	/* the current waveform */
	unsigned int color_line;	/* its outline */
	unsigned int color_peak;	/* max hold */
	enum prefs_max_hold max_hold;
	enum prefs_marker marker;
	enum prefs_speed wf_speed;
	int wf_peak_grid;		/* 1-10: the waterfall's brightest colour at that grid line */
	bool wf_marker_autohide;	/* no marker line in the waterfall */
	int avg[2];			/* Averaging of the MAIN / SUB scope window: 1 off, 2-4 */
};

#define PREFS_COLOR_FILL	0xff4a7cu	/* RS-BA1's defaults: pink, yellow, teal */
#define PREFS_COLOR_LINE	0xffff80u
#define PREFS_COLOR_PEAK	0x00807cu

//
// The audio scope window (the spectrum of the received audio, afft.h)
//

#define PREFS_ASCOPE_SPAN_DEF	3000	/* Hz across the plot */
#define PREFS_ASCOPE_REF_DEF	(-20)	/* dBFS at the top */
#define PREFS_ASCOPE_RANGE_DEF	80	/* dB from the top to the bottom */

struct prefs_ascope {
	int rx;			/* 0 MAIN, 1 SUB */
	int span_hz;		/* 1000-24000, half the sample rate at most */
	int avg;		/* 1 off, 2-8 */
	int ref_db;		/* -60-0 */
	int range_db;		/* 40-120 */
};

// The FreeDV window's REMEMBER SETTINGS (2026-12-25): with keep the next run starts as this
// one was left. All false: MAIN, V2, RECEIVE and TX RADE off
struct prefs_fdv {
	bool keep;
	bool v1;
	bool sub;
	bool receive;
	bool tx;		/* TX RADE lit */
};

struct prefs {

	//
	// The D-STAR book: repeaters, reflectors and calls learned (dstar_rpt, dstar_ref, dstar_call)
	//
	struct dv_book dstar;
	struct dv_access_book dstar_acc;	/* dstar_acc: access repeaters with frequency and shift (core addition 79) */
	char my_locator[9];	/* my_locator: the station's locator, for distances when the rig has no position */
	char fdv_call[16];	/* fdv_call: the call sign FreeDV RADE transmit sends (2026-12-24) */
	struct prefs_fdv fdv;	/* fdv_keep, and with it fdv_v1, fdv_sub, fdv_receive, fdv_tx */
	bool fdvr_on;		/* fdvr_on: FreeDV Reporter (qso.freedv.org) on while RECEIVE runs (2026-12-24) */
	char fdvr_host[64];	/* fdvr_host: another reporter server, host or host:port; "" qso.freedv.org */

	//
	// CW keyer memories M1-M8
	//
	char keyer[PREFS_KEYER_N][PREFS_KEYER_LEN];

	//
	// Windows
	//
	struct prefs_win win[PREFS_WIN_COUNT];

	//
	// Scope windows
	//
	struct prefs_scope scope;

	//
	// Audio scope window
	//
	struct prefs_ascope ascope;

	//
	// Audio devices (Option > Audio): SDL names, "" the default
	//
	char audio_out[PREFS_AUDIO_LEN];	/* RX audio */
	char audio_in[PREFS_AUDIO_LEN];		/* TX audio, the microphone */
	int af[2];				/* AF per receiver (MAIN, SUB), 0-255 */
	bool mute[2];				/* MUTE per receiver */

	//
	// Meters (Option > Meter): bars as RS-BA1, or the arc of libx6100_app
	//
	bool meter_arc;

	//
	// Option > SUB band read: the IC-9700's band exchange (libx6100_app addition 27)
	//
	bool band_exchange;

	//
	// MP-W / MP-R: the memo pads, kept by wfba2 (memopad.h)
	//
	struct memopad memopad;
};

//
// Lifecycle
//

void prefs_init(struct prefs *p);			/* defaults: CQ / 599 / TU keyer texts, RS-BA1 scope */
void prefs_scope_defaults(struct prefs_scope *s);
int prefs_load(struct prefs *p, const char *path);	/* a missing file is no error */
int prefs_save(const struct prefs *p, const char *path);
int prefs_file(char *out, size_t size);			/* <config dir>/wfba2.conf */
