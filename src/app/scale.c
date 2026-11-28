// SPDX-License-Identifier: GPL-3.0-or-later
//
// Display scales and text: frequency, tuning step and the Icom S meter.
//

#include "app/scale.h"

#include <inttypes.h>
#include <stdio.h>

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

uint32_t scale_next_step(uint32_t hz)
{
	static const uint32_t C_STEPS[] = { 10, 100, 500, 1000, 5000, 9000, 10000, 12500, 25000, 100000 };

	for (size_t i = 0; i < sizeof(C_STEPS) / sizeof(C_STEPS[0]); i++) {
		if (C_STEPS[i] > hz)
			return C_STEPS[i];
	}
	return C_STEPS[0];
}

uint64_t scale_round_step(uint64_t hz, uint32_t step_hz)
{
	if (step_hz <= 1)
		return hz;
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
		snprintf(out, size, "\xc2\xb1%uM", half_span_hz / 1000000u);
	else if (half_span_hz % 1000u == 0)
		snprintf(out, size, "\xc2\xb1%uk", half_span_hz / 1000u);
	else
		snprintf(out, size, "\xc2\xb1%u.%uk", half_span_hz / 1000u, (half_span_hz % 1000u) / 100u);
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
