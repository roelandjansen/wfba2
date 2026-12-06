// SPDX-License-Identifier: GPL-3.0-or-later
//
// The audio spectrum: a tone's bin and level, frames per hop, averaging, the rate.
//

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "app/afft.h"

static int G_FAILS;

#define CHECK(cond) do { \
	if (!(cond)) { \
		fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
		G_FAILS++; \
	} \
} while (0)

static struct afft G_A;
static float G_PCM[48000];

// A sine of hz at amplitude amp, one second at rate
static void tone(uint32_t rate, float hz, float amp)
{
	for (uint32_t i = 0; i < rate; i++)
		G_PCM[i] = amp * (float)sin(2.0 * 3.14159265358979323846 * (double)hz * (double)i / (double)rate);
}

static void test_tone(void)
{
	float hz = 0.0f;
	float db = 0.0f;

	// 48 kHz: 4096 points (11.7 Hz bins), 20 frames a second
	afft_init(&G_A, 48000, 20);
	CHECK(G_A.n == 4096 && afft_bins(&G_A) == 2048);
	CHECK(G_A.hop == 2400);
	tone(48000, 700.0f, 0.5f);
	afft_feed(&G_A, G_PCM, 48000);
	CHECK(G_A.frames >= 18 && G_A.frames <= 20);
	CHECK(afft_peak(&G_A, 100.0f, 3000.0f, &hz, &db));
	CHECK(fabsf(hz - 700.0f) < 12.0f);
	CHECK(db > -8.0f && db < -4.0f);		/* half scale: -6 dBFS (Hann scalloping < 1.5 dB) */
	CHECK(afft_db_at(&G_A, 1500.0f, 2500.0f) < -60.0f);	/* far from the tone: down a lot */

	// 12 kHz: 1024 points, the tone at 1 kHz
	afft_init(&G_A, 12000, 10);
	CHECK(G_A.n == 1024);
	tone(12000, 1000.0f, 1.0f);
	afft_feed(&G_A, G_PCM, 12000);
	CHECK(afft_peak(&G_A, 100.0f, 5000.0f, &hz, &db));
	CHECK(fabsf(hz - 1000.0f) < 12.0f && db > -2.0f && db < 1.0f);
}

static void test_small_chunks_and_avg(void)
{
	float hz = 0.0f;
	float db = 0.0f;
	float quiet;

	// Fed in 50 ms pieces as the main loop does: the same frames
	afft_init(&G_A, 24000, 20);
	tone(24000, 600.0f, 0.25f);
	for (uint32_t i = 0; i < 24000; i += 1200)
		afft_feed(&G_A, G_PCM + i, 1200);
	CHECK(G_A.frames >= 18 && G_A.frames <= 20);
	CHECK(afft_peak(&G_A, 100.0f, 3000.0f, &hz, &db) && fabsf(hz - 600.0f) < 12.0f);

	// Averaging over 8: silence after the tone comes down slowly, without: at once
	afft_set_avg(&G_A, 8);
	for (uint32_t i = 0; i < 24000; i++)
		G_PCM[i] = 0.0f;
	afft_feed(&G_A, G_PCM, 2400);	/* two frames of silence */
	quiet = afft_db_at(&G_A, 590.0f, 610.0f);
	CHECK(quiet > -30.0f);
	afft_set_avg(&G_A, 1);
	afft_feed(&G_A, G_PCM, 4800);
	CHECK(afft_db_at(&G_A, 590.0f, 610.0f) <= AFFT_FLOOR_DB + 1.0f);

	// No rate: nothing
	afft_init(&G_A, 0, 20);
	afft_feed(&G_A, G_PCM, 1000);
	CHECK(G_A.frames == 0 && !afft_peak(&G_A, 0.0f, 1000.0f, &hz, &db));
}

int main(void)
{
	test_tone();
	test_small_chunks_and_avg();

	if (G_FAILS != 0) {
		fprintf(stderr, "test_afft: %d failure(s)\n", G_FAILS);
		return EXIT_FAILURE;
	}
	printf("test_afft: ok\n");
	return EXIT_SUCCESS;
}
