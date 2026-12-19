// SPDX-License-Identifier: GPL-3.0-or-later
//
// Display scales and text: frequency, tuning step and the Icom S meter.
//

#include "app/scale.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

//
// Text
//

void scale_freq_text(uint64_t hz, bool one_hz, char *out, size_t size)
{
	const unsigned int khz = (unsigned int)((hz / 1000u) % 1000u);

	if (one_hz)
		snprintf(out, size, "%" PRIu64 ".%03u.%03u", hz / 1000000u, khz, (unsigned int)(hz % 1000u));
	else
		snprintf(out, size, "%" PRIu64 ".%03u.%02u", hz / 1000000u, khz, (unsigned int)((hz / 10u) % 100u));
}

void scale_step_text(uint32_t hz, char *out, size_t size)
{
	if (hz >= 1000u && hz % 1000u == 0)
		snprintf(out, size, "TS-%uk", hz / 1000u);
	else if (hz >= 1000u && hz % 100u == 0)
		snprintf(out, size, "TS-%u.%uk", hz / 1000u, (hz % 1000u) / 100u);
	else if (hz >= 1000u)
		snprintf(out, size, "TS-%u.%03uk", hz / 1000u, hz % 1000u);
	else
		snprintf(out, size, "TS-%u", hz);
}

//
// S meter
//

static int clamp_raw(int raw)
{
	return raw < 0 ? 0 : (raw > SCALE_S_MAX ? SCALE_S_MAX : raw);
}

int scale_s_ticks(int raw, int ticks)
{
	return (clamp_raw(raw) * ticks + SCALE_S_MAX / 2) / SCALE_S_MAX;
}

int scale_s_pos(int raw, int width)
{
	return clamp_raw(raw) * width / SCALE_S_MAX;
}

int scale_s_raw(int s_unit, int over_db)
{
	if (over_db > 0)
		return clamp_raw(SCALE_S9 + over_db * 2);	/* 40 per 20 dB */
	if (s_unit < 0)
		s_unit = 0;
	if (s_unit > 9)
		s_unit = 9;
	return s_unit * SCALE_S9 / 9;
}

//
// Steps
//

// The TS key's steps: libx6100_app's list (2026-12-19: 1, 50, 2.5k, 6.25k, 8.333k for
// airband were missing), round
uint32_t scale_next_step(uint32_t hz)
{
	static const uint32_t C_STEPS[] = { 1, 10, 50, 100, 500, 1000, 2500, 5000, 6250, 8333, 9000, 10000,
		12500, 25000, 100000 };

	for (size_t i = 0; i < sizeof(C_STEPS) / sizeof(C_STEPS[0]); i++) {
		if (C_STEPS[i] > hz)
			return C_STEPS[i];
	}
	return C_STEPS[0];
}

// To the nearest step; 8.333 kHz on the airband grid, 25 kHz / 3 (as the core's
// rig_round_frequency: multiples of 8333 Hz drift off the channels)
uint64_t scale_round_step(uint64_t hz, uint32_t step_hz)
{
	if (step_hz <= 1)
		return hz;
	if (step_hz == 8333u)
		return ((hz * 3u + 12500u) / 25000u * 25000u + 1u) / 3u;
	return (hz + step_hz / 2) / step_hz * step_hz;
}

//
// Scope
//

uint64_t scale_scope_freq(uint64_t low, uint64_t high, int width, int x)
{
	if (width <= 0 || high <= low)
		return low;
	if (x < 0)
		x = 0;
	if (x >= width)
		x = width - 1;
	return low + (high - low) * (uint64_t)x / (uint64_t)width + (high - low) / (uint64_t)width / 2;
}

int scale_scope_x(uint64_t low, uint64_t high, int width, uint64_t hz)
{
	if (width <= 0 || high <= low || hz < low || hz >= high)
		return -1;
	return (int)((hz - low) * (uint64_t)width / (high - low));
}

void scale_edge_text(uint64_t hz, char *out, size_t size)
{
	snprintf(out, size, "%" PRIu64 ".%03u", hz / 1000000u, (unsigned int)((hz / 1000u) % 1000u));
}

void scale_span_text(uint32_t half_span_hz, char *out, size_t size)
{
	if (half_span_hz >= 1000000u && half_span_hz % 1000000u == 0)
		snprintf(out, size, "+/-%uM", half_span_hz / 1000000u);
	else if (half_span_hz % 1000u == 0)
		snprintf(out, size, "+/-%uk", half_span_hz / 1000u);
	else
		snprintf(out, size, "+/-%u.%uk", half_span_hz / 1000u, (half_span_hz % 1000u) / 100u);
}

void scale_average(float *avg, const uint8_t *in, size_t len, int n, bool reset)
{
	const float w = n <= 1 ? 1.0f : 1.0f / (float)n;

	for (size_t i = 0; i < len; i++) {
		if (reset || n <= 1)
			avg[i] = (float)in[i];
		else
			avg[i] += ((float)in[i] - avg[i]) * w;
	}
}

//
// TX meters
//

static int clamp_ticks(int n, int ticks)
{
	return n < 0 ? 0 : (n > ticks ? ticks : n);
}

int scale_po_percent(int raw)
{
	if (raw <= 0)
		return 0;
	if (raw <= 143)
		return (raw * 50 + 71) / 143;
	if (raw <= 213)
		return 50 + ((raw - 143) * 50 + 35) / 70;
	return 100;
}

int scale_po_ticks(int raw, int ticks)
{
	static const int C_MARKS[] = { 0, 10, 25, 50, 100 };
	const int pct = scale_po_percent(raw);
	const int quarter = ticks / 4;

	for (int i = 0; i < 4; i++) {
		if (pct <= C_MARKS[i + 1])
			return clamp_ticks(i * quarter + (pct - C_MARKS[i]) * quarter / (C_MARKS[i + 1] - C_MARKS[i]), ticks);
	}
	return ticks;
}

int scale_alc_ticks(int raw, int ticks)
{
	return clamp_ticks(raw * ticks / 120, ticks);
}

int scale_comp_ticks(double db, int ticks)
{
	return clamp_ticks((int)(db * (double)ticks / 25.0 + 0.5), ticks);
}

int scale_swr_ticks(double swr, int ticks)
{
	return clamp_ticks((int)((swr - 1.0) * (double)ticks / 2.5 + 0.5), ticks);
}

//
// Scope labels and levels
//

void scale_axis_text(uint64_t hz, uint64_t step_hz, char *out, size_t size)
{
	const unsigned int khz = (unsigned int)((hz / 1000u) % 1000u);

	if (step_hz % 10000u == 0)
		snprintf(out, size, "%" PRIu64 ".%02u", hz / 1000000u, (unsigned int)((hz / 10000u) % 100u));
	else if (hz % 1000u == 0)
		snprintf(out, size, "%" PRIu64 ".%03u", hz / 1000000u, khz);
	else
		snprintf(out, size, "%" PRIu64 ".%03u%u", hz / 1000000u, khz, (unsigned int)((hz / 100u) % 10u));
}

void scale_ref_text(int tenths, char *out, size_t size)
{
	const int a = tenths < 0 ? -tenths : tenths;

	if (tenths == 0)
		snprintf(out, size, "+/-0.0 dB");
	else
		snprintf(out, size, "%c%d.%d dB", tenths < 0 ? '-' : '+', a / 10, a % 10);
}

int scale_wf_level(int v, int amp_max, int peak_grid)
{
	const int top = (amp_max > 0 ? amp_max : 200) * (peak_grid < 1 ? 1 : (peak_grid > 10 ? 10 : peak_grid)) / 10;
	const int level = v <= 0 ? 0 : v * 255 / (top > 0 ? top : 1);

	return level > 255 ? 255 : level;
}

int scale_filter_centre(const char *mode, int width_hz)
{
	const int off = 100 + width_hz / 2;	/* the passband starts some 100 Hz off the carrier */

	if (mode == NULL || width_hz <= 0)
		return 0;
	if (strcmp(mode, "USB") == 0 || strcmp(mode, "PSK") == 0)
		return off;
	if (strcmp(mode, "LSB") == 0 || strcmp(mode, "PSK-R") == 0)
		return -off;
	return 0;	/* CW, RTTY, AM, FM: the carrier is the centre */
}

bool scale_parse_mhz(const char *text, uint64_t *hz)
{
	uint64_t mhz = 0;
	uint64_t frac = 0;
	int digits = 0;
	int frac_digits = 0;
	const char *p = text;

	while (*p == ' ')
		p++;
	for (; *p >= '0' && *p <= '9'; p++, digits++) {
		if (mhz > 100000u)
			return false;
		mhz = mhz * 10u + (uint64_t)(*p - '0');
	}
	if (*p == '.') {
		for (p++; *p >= '0' && *p <= '9'; p++) {
			if (frac_digits < 6) {
				frac = frac * 10u + (uint64_t)(*p - '0');
				frac_digits++;
			}
			digits++;
		}
	}
	while (*p == ' ')
		p++;
	if (*p != '\0' || digits == 0)
		return false;
	for (; frac_digits < 6; frac_digits++)
		frac *= 10u;
	*hz = mhz * 1000000u + frac;
	return true;
}

//
// Po for the arc meter
//

// A 10 W portable (IC-705, X6100) on its battery or charger gives 5 W, 10 W on external
// power (2026-12-06): Vd (the supply) under 10 V, as the app's band_powers
static bool G_BATTERY;

void scale_set_supply(bool valid, double vd)
{
	G_BATTERY = valid && vd > 1.0 && vd < 10.0;
}

static void band_powers(const struct rig_def *def, uint64_t hz, double *here, double *top)
{
	*here = 0.0;
	*top = 0.0;
	if (def == NULL)
		return;
	for (size_t i = 0; i < def->n_bands && i < RIG_MAX_BANDS; i++) {
		if (def->bands[i].power > *top)
			*top = def->bands[i].power;
		if (*here == 0.0 && hz >= def->bands[i].start && hz <= def->bands[i].end && def->bands[i].power > 0.0)
			*here = def->bands[i].power;
	}
	if (G_BATTERY && *top > 0.0 && *top <= 10.0) {
		*here = *here > 5.0 ? 5.0 : *here;
		*top = *top > 5.0 ? 5.0 : *top;
	}
}

double scale_po_full_w(const struct rig_def *def, uint64_t hz)
{
	double here;
	double strongest;
	double top = 0.0;

	band_powers(def, hz, &here, &strongest);
	if (here > 0.0) {
		top = here;
	} else if (def != NULL) {
		for (size_t i = 0; i < def->n_meters; i++) {
			if (strcmp(def->meters[i].meter, "Power") == 0 && def->meters[i].actual > top)
				top = def->meters[i].actual;
		}
	}
	if (top > 0.0 && top <= 6.0)
		return 5.0;	/* a portable on its battery */
	if (top <= 15.0)
		return 10.0;
	if (top <= 150.0)
		return 100.0;
	return 200.0;
}

double scale_po_watts(const struct rig_def *def, uint64_t hz, double table_w)
{
	double here;
	double strongest;

	band_powers(def, hz, &here, &strongest);
	return here > 0.0 && strongest > 0.0 ? table_w * here / strongest : table_w;
}

size_t scale_scope_data_len(const uint8_t *bins, size_t len)
{
	size_t n = len;
	const size_t run_min = len / 50 > 3 ? len / 50 : 3;

	while (n > 0 && bins[n - 1] == 0)
		n--;
	// All zero: a very quiet row (REF far down), not missing data
	return n > 0 && len - n >= run_min ? n : len;
}

//
// The clock: UTC with Z, local time with its offset as +hh:mm (strftime gives +hhmm)
//

void scale_clock_text(time_t t, char *out, size_t size)
{
	struct tm u;
	struct tm l;
	char utc[32];
	char lt[32];
	char off[8];

	if (gmtime_r(&t, &u) == NULL || localtime_r(&t, &l) == NULL) {
		snprintf(out, size, "%s", "");
		return;
	}
	strftime(utc, sizeof(utc), "%Y-%m-%dT%H:%M:%SZ", &u);
	strftime(lt, sizeof(lt), "%Y-%m-%dT%H:%M:%S", &l);
	if (strftime(off, sizeof(off), "%z", &l) != 5)
		snprintf(off, sizeof(off), "%s", "+0000");
	snprintf(out, size, "UTC %s LT %s%.3s:%.2s", utc, lt, off, off + 3);
}

//
// The network figures (libx6100_app addition 37), as wfview's, each number in a
// field of its own width (shown in fixed cells: nothing moves)
//

void scale_net_text(int rx_latency_ms, int rtt_ms, uint32_t sent, uint32_t lost, char *out, size_t size)
{
	char rx[16];
	char rtt[16];

	if (rx_latency_ms > 0)
		snprintf(rx, sizeof(rx), "%d", rx_latency_ms);
	else
		snprintf(rx, sizeof(rx), "%s", "---");
	if (rtt_ms >= 0)
		snprintf(rtt, sizeof(rtt), "%d", rtt_ms);
	else
		snprintf(rtt, sizeof(rtt), "%s", "---");
	snprintf(out, size, "latency %4s ms | rtt %3s ms | loss %5" PRIu32 " / %7" PRIu32, rx, rtt, lost, sent);
}

double scale_rf_power_w(const struct rig_def *def, uint64_t hz, int level, bool am)
{
	double here;
	double strongest;

	band_powers(def, hz, &here, &strongest);
	if (here <= 0.0 || level < 0)
		return 0.0;
	return here * (am ? 0.25 : 1.0) * (double)(level > 255 ? 255 : level) / 255.0;
}

void scale_passband(const char *mode, int width_hz, int *lo_hz, int *hi_hz)
{
	int w = width_hz;
	int c;

	if (mode == NULL)
		mode = "";
	if (strcmp(mode, "WFM") == 0)
		w = 200000;	/* the rig answers its FM filter's width there */
	else if (w <= 0 && strstr(mode, "CW") != NULL)
		w = 500;
	else if (w <= 0 && strstr(mode, "AM") != NULL)
		w = 6000;
	else if (w <= 0 && strstr(mode, "FM") != NULL)
		w = 12000;
	else if (w <= 0)
		w = 2400;
	c = scale_filter_centre(mode, w);
	*lo_hz = c - w / 2;
	*hi_hz = c + w / 2;
}
