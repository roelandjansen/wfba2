// SPDX-License-Identifier: GPL-3.0-or-later
//
// The audio spectrum of the received audio for the audio scope window: a Hann windowed
// FFT over the last N samples, a frame every rate / fps samples, the power of each bin
// in dB relative to a full scale sine (0 dBFS), averaged over frames if asked. The rigs
// send no audio scope data of their own (CI-V 27 00 is the RF scope only), so it is
// computed from the RX audio wfba2 already receives.
//

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define AFFT_MAX_N	4096
#define AFFT_FLOOR_DB	(-140.0f)

struct afft {
	uint32_t rate;
	size_t n;			/* the FFT size: bins of about 12 Hz at any rate */
	size_t hop;			/* samples between frames */
	size_t have;			/* samples in hist (up to n) */
	size_t since;			/* samples since the last frame */
	int avg_n;			/* 1 off, 2-8: frames averaged (exponentially) */
	bool avg_fresh;			/* the average starts from the next frame */
	uint32_t frames;		/* frames made so far */
	float hist[AFFT_MAX_N];		/* the last n samples, oldest first */
	float win[AFFT_MAX_N];
	float win_sum;
	float re[AFFT_MAX_N];
	float im[AFFT_MAX_N];
	float tw_re[AFFT_MAX_N / 2];
	float tw_im[AFFT_MAX_N / 2];
	float pow_avg[AFFT_MAX_N / 2];	/* power per bin, averaged */
	float db[AFFT_MAX_N / 2];	/* the last frame, dBFS */
};

//
// Set up for a sample rate (0: nothing until a rate comes) and a frame rate
//

void afft_init(struct afft *a, uint32_t rate, uint32_t fps);
void afft_reset(struct afft *a);			/* the history and the average gone */
void afft_set_avg(struct afft *a, int n);		/* 1 off, 2-8 */

//
// Samples in (-1..1); a new frame for every hop samples once n have come
//

void afft_feed(struct afft *a, const float *pcm, size_t n);

//
// Results
//

size_t afft_bins(const struct afft *a);			/* n / 2 */
float afft_bin_hz(const struct afft *a);
float afft_db_at(const struct afft *a, float lo_hz, float hi_hz);	/* the strongest bin in a range */
bool afft_peak(const struct afft *a, float lo_hz, float hi_hz, float *hz, float *db);
