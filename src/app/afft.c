// SPDX-License-Identifier: GPL-3.0-or-later
//
// The audio spectrum. See afft.h.
//

#include "app/afft.h"

#include <math.h>
#include <string.h>

#define C_PI	3.14159265358979323846

//
// Set-up
//

// The FFT size for a rate: the power of two that gives bins of about 12 Hz or finer
static size_t size_for(uint32_t rate)
{
	size_t n = 256;

	while (n < AFFT_MAX_N && (float)rate / (float)n > 12.0f)
		n *= 2;
	return n;
}

void afft_init(struct afft *a, uint32_t rate, uint32_t fps)
{
	const int avg_n = a->avg_n >= 1 && a->avg_n <= 8 ? a->avg_n : 1;

	memset(a, 0, sizeof(*a));
	a->avg_n = avg_n;
	a->rate = rate;
	if (rate == 0)
		return;
	a->n = size_for(rate);
	a->hop = fps > 0 ? rate / fps : a->n;
	if (a->hop == 0)
		a->hop = 1;
	for (size_t i = 0; i < a->n; i++) {
		a->win[i] = (float)(0.5 - 0.5 * cos(2.0 * C_PI * (double)i / (double)(a->n - 1)));
		a->win_sum += a->win[i];
	}
	for (size_t k = 0; k < a->n / 2; k++) {
		a->tw_re[k] = (float)cos(-2.0 * C_PI * (double)k / (double)a->n);
		a->tw_im[k] = (float)sin(-2.0 * C_PI * (double)k / (double)a->n);
	}
	a->avg_fresh = true;
	for (size_t k = 0; k < a->n / 2; k++)
		a->db[k] = AFFT_FLOOR_DB;
}

void afft_reset(struct afft *a)
{
	a->have = 0;
	a->since = 0;
	a->avg_fresh = true;
	for (size_t k = 0; k < a->n / 2; k++)
		a->db[k] = AFFT_FLOOR_DB;
}

void afft_set_avg(struct afft *a, int n)
{
	if (n < 1)
		n = 1;
	if (n > 8)
		n = 8;
	a->avg_n = n;
}

//
// The FFT: iterative radix 2, in place on re / im
//

static void fft(struct afft *a)
{
	const size_t n = a->n;
	size_t j = 0;

	// Bit reversed order
	for (size_t i = 1; i < n; i++) {
		size_t bit = n >> 1;

		while (j & bit) {
			j ^= bit;
			bit >>= 1;
		}
		j |= bit;
		if (i < j) {
			float t = a->re[i];

			a->re[i] = a->re[j];
			a->re[j] = t;
			t = a->im[i];
			a->im[i] = a->im[j];
			a->im[j] = t;
		}
	}

	// Butterflies
	for (size_t len = 2; len <= n; len <<= 1) {
		const size_t half = len >> 1;
		const size_t step = n / len;

		for (size_t i = 0; i < n; i += len) {
			for (size_t k = 0; k < half; k++) {
				const float wr = a->tw_re[k * step];
				const float wi = a->tw_im[k * step];
				const size_t p = i + k;
				const size_t q = p + half;
				const float tr = a->re[q] * wr - a->im[q] * wi;
				const float ti = a->re[q] * wi + a->im[q] * wr;

				a->re[q] = a->re[p] - tr;
				a->im[q] = a->im[p] - ti;
				a->re[p] += tr;
				a->im[p] += ti;
			}
		}
	}
}

// One frame from the history: windowed, transformed, averaged, in dBFS (a full scale
// sine on a bin reads 0 dB: the amplitude scaled by 2 / the window's sum)
static void frame(struct afft *a)
{
	const size_t bins = a->n / 2;
	const float scale = a->win_sum > 0.0f ? 2.0f / a->win_sum : 0.0f;

	for (size_t i = 0; i < a->n; i++) {
		a->re[i] = a->hist[i] * a->win[i];
		a->im[i] = 0.0f;
	}
	fft(a);
	for (size_t k = 0; k < bins; k++) {
		const float re = a->re[k] * scale;
		const float im = a->im[k] * scale;
		const float p = re * re + im * im;

		if (a->avg_fresh || a->avg_n <= 1)
			a->pow_avg[k] = p;
		else
			a->pow_avg[k] += (p - a->pow_avg[k]) / (float)a->avg_n;
		a->db[k] = a->pow_avg[k] > 1e-14f ? 10.0f * log10f(a->pow_avg[k]) : AFFT_FLOOR_DB;
		if (a->db[k] < AFFT_FLOOR_DB)
			a->db[k] = AFFT_FLOOR_DB;
	}
	a->avg_fresh = false;
	a->frames++;
}

void afft_feed(struct afft *a, const float *pcm, size_t n)
{
	if (a->n == 0)
		return;
	while (n > 0) {
		// Up to the next frame, or what is left
		size_t m = a->hop - (a->since % a->hop);

		if (m > n)
			m = n;
		if (m > a->n)
			m = a->n;

		// The history moves on by m
		if (a->have + m > a->n) {
			const size_t drop = a->have + m - a->n;

			memmove(a->hist, a->hist + drop, (a->have - drop) * sizeof(float));
			a->have -= drop;
		}
		memcpy(a->hist + a->have, pcm, m * sizeof(float));
		a->have += m;
		a->since += m;
		pcm += m;
		n -= m;

		if (a->since >= a->hop) {
			a->since = 0;
			if (a->have == a->n)
				frame(a);
		}
	}
}

//
// Results
//

size_t afft_bins(const struct afft *a)
{
	return a->n / 2;
}

float afft_bin_hz(const struct afft *a)
{
	return a->n > 0 ? (float)a->rate / (float)a->n : 0.0f;
}

// The bins of a range, clamped; false when there is none
static bool bin_range(const struct afft *a, float lo_hz, float hi_hz, size_t *lo, size_t *hi)
{
	const float bw = afft_bin_hz(a);
	float l;
	float h;

	if (a->n == 0 || bw <= 0.0f)
		return false;
	l = lo_hz / bw;
	h = hi_hz / bw;
	if (h < l)
		h = l;
	*lo = l < 0.0f ? 0 : (size_t)(l + 0.5f);
	*hi = (size_t)(h + 0.5f);
	if (*hi >= a->n / 2)
		*hi = a->n / 2 - 1;
	return *lo <= *hi;
}

float afft_db_at(const struct afft *a, float lo_hz, float hi_hz)
{
	size_t lo;
	size_t hi;
	float best = AFFT_FLOOR_DB;

	if (!bin_range(a, lo_hz, hi_hz, &lo, &hi))
		return AFFT_FLOOR_DB;
	for (size_t k = lo; k <= hi; k++)
		if (a->db[k] > best)
			best = a->db[k];
	return best;
}

bool afft_peak(const struct afft *a, float lo_hz, float hi_hz, float *hz, float *db)
{
	size_t lo;
	size_t hi;
	size_t at;

	if (a->frames == 0 || !bin_range(a, lo_hz, hi_hz, &lo, &hi))
		return false;
	if (lo == 0)
		lo = 1;		/* not DC */
	if (lo > hi)
		return false;
	at = lo;
	for (size_t k = lo; k <= hi; k++)
		if (a->db[k] > a->db[at])
			at = k;
	*hz = (float)at * afft_bin_hz(a);
	*db = a->db[at];
	return true;
}
