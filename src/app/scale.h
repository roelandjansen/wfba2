// SPDX-License-Identifier: GPL-3.0-or-later
//
// Display scales and text: frequency, tuning step and the Icom S meter.
//

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

#include "core/rigfile.h"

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

// The clock (status bar): the computer's time in ISO 8601, UTC and local time:
// "UTC 2026-11-29T15:11:45Z LT 2026-11-29T16:11:45+01:00"
void scale_clock_text(time_t t, char *out, size_t size);

// The network, as wfview's status line, in fields of fixed width:
// "latency  152 ms | rtt   3 ms | loss     0 /    1234" (spaces shown as wide as digits)
// unknown values as "---"
void scale_net_text(int rx_latency_ms, int rtt_ms, uint32_t sent, uint32_t lost, char *out, size_t size);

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
uint64_t scale_round_step(uint64_t hz, uint32_t step_hz);	/* to the nearest multiple */

//
// Scope: pixel <-> frequency over [low, high) on a width of pixels, edge and span text
//

uint64_t scale_scope_freq(uint64_t low, uint64_t high, int width, int x);
int scale_scope_x(uint64_t low, uint64_t high, int width, uint64_t hz);	/* -1 outside */
void scale_edge_text(uint64_t hz, char *out, size_t size);		/* "5.400", "1296.100" */
void scale_span_text(uint32_t half_span_hz, char *out, size_t size);	/* "+/-25k", "+/-2.5k", "+/-1M" (the fonts have no ±) */

// Exponential average of a scope row into avg (as floats), n = 1 off, 2-4 the weight
void scale_average(float *avg, const uint8_t *in, size_t len, int n, bool reset);

//
// TX meters as lit ticks of a row of ticks: Po from the raw reading (Icom: 143 = 50 %,
// 213 = 100 %) on the S/Po row's 0 / 10 / 25 / 50 / 100 % scale (a quarter of the row
// each); ALC from the raw reading, the row the ALC zone (0-120); COMP in dB (0-25);
// SWR as the ratio (1.0-3.5)
//

int scale_po_percent(int raw);
int scale_po_ticks(int raw, int ticks);
int scale_alc_ticks(int raw, int ticks);
int scale_comp_ticks(double db, int ticks);
int scale_swr_ticks(double swr, int ticks);

//
// Scope labels and levels (RS-BA1): the axis in MHz (two decimals where the steps are
// whole 10 kHz, else three: "14.02", "7.0125"); REF with its sign ("+/-0.0 dB" at 0,
// the fonts have no plus-minus); a waterfall level 0-255, the brightest at the grid
// line peak_grid (1-10) of the amplitude; the filter centre's offset from the carrier
//

void scale_axis_text(uint64_t hz, uint64_t step_hz, char *out, size_t size);
void scale_ref_text(int tenths, char *out, size_t size);
int scale_wf_level(int v, int amp_max, int peak_grid);
int scale_filter_centre(const char *mode, int width_hz);

// The passband as offsets from the carrier (lo < hi), as libx6100_app's scope overlay: the
// filter width around the filter centre; a width not known yet the mode's usual one
// (CW 500, AM 6000, FM 12000, else 2400); WFM a broadcast channel, 200 kHz
void scale_passband(const char *mode, int width_hz, int *lo_hz, int *hi_hz);

// A frequency typed in MHz ("14.350", "7", " 0.475 "), to 1 Hz: false if it is none
bool scale_parse_mhz(const char *text, uint64_t *hz);

//
// The arc meter's Po (as libx6100_app's ui.c): the full scale 10, 100 or 200 W from the
// band's power in the rig file (else the top of its Po table), and the watts of a Po
// table reading for that band (the table is for the strongest band)
//

double scale_po_full_w(const struct rig_def *def, uint64_t hz);
double scale_po_watts(const struct rig_def *def, uint64_t hz, double table_w);

// The RF POWER setting (0-255) in W for the band hz is in: the band's full power from
// the rig file times the setting, a quarter in AM (Icom's AM carrier); 0 not known
double scale_rf_power_w(const struct rig_def *def, uint64_t hz, int level, bool am);

// The supply voltage (Vd): a 10 W portable under 10 V (battery, charger) counts as 5 W
void scale_set_supply(bool valid, double vd);

//
// A scope row that ends in a run of zero bins (the X6100 at its widest span sends no
// data for the top of it): the bins with data, else len. A run shorter than 2 % of the
// row (at least 3) is a quiet signal, not missing data
//

size_t scale_scope_data_len(const uint8_t *bins, size_t len);
