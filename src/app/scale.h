// SPDX-License-Identifier: GPL-3.0-or-later
//
// Display scales and text: frequency, tuning step and the Icom S meter.
//

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

//
// Icom S meter reading (CI-V 15 02): 0 = S0, 120 = S9, 241 = S9+60 dB, linear in
// between (S units below S9, 20 dB per 40 above)
//

#define SCALE_S_MAX	241
#define SCALE_S9	120

//
// Text
//

// RS-BA1 style: MHz.kHz.10Hz ("5.450.00"); with one_hz the last digit too ("5.450.000")
void scale_freq_text(uint64_t hz, bool one_hz, char *out, size_t size);

// The tuning step tag: "TS-100", "TS-1k", "TS-12.5k", "TS-1"
void scale_step_text(uint32_t hz, char *out, size_t size);

//
// S meter
//

int scale_s_ticks(int raw, int ticks);		/* lit ticks of a bar of ticks for raw */
int scale_s_pos(int raw, int width);		/* x of raw on a bar of width pixels */
int scale_s_raw(int s_unit, int over_db);	/* the raw value of S1-S9, or S9 + 20 / 40 / 60 */

//
// Tuning steps the TS button cycles through
//

uint32_t scale_next_step(uint32_t hz);
