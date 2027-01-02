// SPDX-License-Identifier: GPL-3.0-or-later
//
// C4FM transmit test (2027-01-02; libx6100_app addition 97): does the rig send C4FM cleanly?
// A press sets MAIN to FM-D (or FM) FIL1, keys the rig, sends about 10 s of a fixed C4FM signal (the
// call sign, silence for voice) in place of the microphone, unkeys and puts the mode back.
// A second press, the rig unkeyed by anything else or a lost connection ends it earlier. The
// core's own guards (heartbeat, time-out, SWR, transmit inhibit) hold as for any PTT.
//

#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "app/link.h"

#define C4FM_TXTEST_LEVEL_MIN	(-30)		/* dB */

void c4fm_txtest_press(void);				// starts it, or ends it
void c4fm_txtest_pass(const struct link_view *v);	// each main loop pass
void c4fm_txtest_stop(void);				// right before a disconnect: unkeyed, the mode back with it
bool c4fm_txtest_running(void);
// What it does or how it ended, "" nothing to say; true: something went wrong
bool c4fm_txtest_note(char *out, size_t n);

//
// Settings, kept until the program ends; they hold from the next press on
//

int c4fm_txtest_level(void);				// the outer symbols, dB under full scale
void c4fm_txtest_set_level(int db);
bool c4fm_txtest_fm_d(void);				// FM-D, else FM (what some rigs want for their 9600 bps setting)
void c4fm_txtest_set_fm_d(bool on);
bool c4fm_txtest_invert(void);
void c4fm_txtest_set_invert(bool on);
bool c4fm_txtest_deemph(void);				// for a rig that raises the highs in FM-D
void c4fm_txtest_set_deemph(bool on);
