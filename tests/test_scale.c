// SPDX-License-Identifier: GPL-3.0-or-later
//
// Display scales and text.
//

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app/scale.h"

static int G_FAILS;

#define CHECK(cond) do { \
	if (!(cond)) { \
		fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
		G_FAILS++; \
	} \
} while (0)

static void check_text(const char *got, const char *want)
{
	if (strcmp(got, want) != 0) {
		fprintf(stderr, "text: got \"%s\", want \"%s\"\n", got, want);
		G_FAILS++;
	}
}

static void test_freq(void)
{
	char t[32];

	scale_freq_text(5450000, false, t, sizeof(t));
	check_text(t, "5.450.00");
	scale_freq_text(5451620, false, t, sizeof(t));
	check_text(t, "5.451.62");
	scale_freq_text(14074005, false, t, sizeof(t));
	check_text(t, "14.074.00");		/* 10 Hz shown, the 1 Hz digit dropped */
	scale_freq_text(14074005, true, t, sizeof(t));
	check_text(t, "14.074.005");
	scale_freq_text(1296123450, false, t, sizeof(t));
	check_text(t, "1296.123.45");
	scale_freq_text(135000, false, t, sizeof(t));
	check_text(t, "0.135.00");
}

static void test_step(void)
{
	char t[32];

	scale_step_text(100, t, sizeof(t));
	check_text(t, "TS-100");
	scale_step_text(1, t, sizeof(t));
	check_text(t, "TS-1");
	scale_step_text(1000, t, sizeof(t));
	check_text(t, "TS-1k");
	scale_step_text(12500, t, sizeof(t));
	check_text(t, "TS-12.5k");
	scale_step_text(8333, t, sizeof(t));
	check_text(t, "TS-8.333k");

	CHECK(scale_next_step(100) == 500);
	CHECK(scale_next_step(1) == 10);
	CHECK(scale_next_step(100000) == 10);		/* round */
	CHECK(scale_next_step(5000) == 9000);
}

static void test_s_meter(void)
{
	CHECK(scale_s_raw(0, 0) == 0);
	CHECK(scale_s_raw(9, 0) == 120);
	CHECK(scale_s_raw(1, 0) == 13);
	CHECK(scale_s_raw(9, 20) == 160);
	CHECK(scale_s_raw(9, 60) == 240);
	CHECK(scale_s_raw(9, 90) == 241);		/* clamped */

	CHECK(scale_s_ticks(0, 60) == 0);
	CHECK(scale_s_ticks(241, 60) == 60);
	CHECK(scale_s_ticks(120, 60) == 30);		/* S9 halfway */
	CHECK(scale_s_ticks(-5, 60) == 0);
	CHECK(scale_s_ticks(999, 60) == 60);

	CHECK(scale_s_pos(0, 240) == 0);
	CHECK(scale_s_pos(241, 240) == 240);
	CHECK(scale_s_pos(120, 240) == 119);
}

int main(void)
{
	test_freq();
	test_step();
	test_s_meter();

	if (G_FAILS != 0) {
		fprintf(stderr, "test_scale: %d failed\n", G_FAILS);
		return EXIT_FAILURE;
	}
	printf("test_scale: ok\n");
	return EXIT_SUCCESS;
}
