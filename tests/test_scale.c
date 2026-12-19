// SPDX-License-Identifier: GPL-3.0-or-later
//
// Display scales and text.
//

#include <math.h>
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
	CHECK(scale_next_step(100000) == 1);		/* round */
	CHECK(scale_next_step(5000) == 6250);		/* the app's steps (2026-12-19) */
	CHECK(scale_next_step(6250) == 8333 && scale_next_step(8333) == 9000);
	CHECK(scale_round_step(118010000, 8333) == 118008333);	/* airband grid */
	CHECK(scale_round_step(118024000, 8333) == 118025000);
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

static void test_scope(void)
{
	char t[32];
	float avg[3];
	const uint8_t a[3] = { 0, 100, 200 };
	const uint8_t b[3] = { 100, 100, 0 };

	CHECK(scale_round_step(7074049, 100) == 7074000);
	CHECK(scale_round_step(7074050, 100) == 7074100);
	CHECK(scale_round_step(7074049, 1) == 7074049);

	/* 7.000-7.100 MHz over 100 px: 1 kHz per pixel, the middle of the pixel */
	CHECK(scale_scope_freq(7000000, 7100000, 100, 0) == 7000500);
	CHECK(scale_scope_freq(7000000, 7100000, 100, 50) == 7050500);
	CHECK(scale_scope_freq(7000000, 7100000, 100, 500) == 7099500);	/* clamped */
	CHECK(scale_scope_freq(7000000, 7000000, 100, 5) == 7000000);
	CHECK(scale_scope_x(7000000, 7100000, 100, 7050000) == 50);
	CHECK(scale_scope_x(7000000, 7100000, 100, 7000000) == 0);
	CHECK(scale_scope_x(7000000, 7100000, 100, 7100000) == -1);
	CHECK(scale_scope_x(7000000, 7100000, 100, 6999999) == -1);

	scale_edge_text(5400000, t, sizeof(t));
	check_text(t, "5.400");
	scale_edge_text(1296100000, t, sizeof(t));
	check_text(t, "1296.100");

	scale_span_text(25000, t, sizeof(t));
	check_text(t, "+/-25k");
	scale_span_text(2500, t, sizeof(t));
	check_text(t, "+/-2.5k");
	scale_span_text(1000000, t, sizeof(t));
	check_text(t, "+/-1M");

	scale_average(avg, a, 3, 2, true);
	CHECK(avg[0] == 0.0f && avg[2] == 200.0f);
	scale_average(avg, b, 3, 2, false);
	CHECK(avg[0] == 50.0f && avg[1] == 100.0f && avg[2] == 100.0f);
	scale_average(avg, b, 3, 1, false);
	CHECK(avg[0] == 100.0f && avg[2] == 0.0f);
}

static void test_tx_meters(void)
{
	CHECK(scale_po_percent(0) == 0);
	CHECK(scale_po_percent(143) == 50);
	CHECK(scale_po_percent(213) == 100);
	CHECK(scale_po_percent(255) == 100);
	CHECK(scale_po_percent(178) == 75);

	// 0 / 10 / 25 / 50 / 100 % at a quarter of the row each (60 ticks: 15 a quarter)
	CHECK(scale_po_ticks(0, 60) == 0);
	CHECK(scale_po_ticks(143, 60) == 45);
	CHECK(scale_po_ticks(213, 60) == 60);
	CHECK(scale_po_ticks(29, 60) == 15);		/* 10 % */
	CHECK(scale_po_ticks(72, 60) == 30);		/* 25 % */

	CHECK(scale_alc_ticks(60, 60) == 30);
	CHECK(scale_alc_ticks(200, 60) == 60);
	CHECK(scale_comp_ticks(12.5, 60) == 30);
	CHECK(scale_comp_ticks(-3.0, 60) == 0);
	CHECK(scale_swr_ticks(1.0, 60) == 0);
	CHECK(scale_swr_ticks(2.0, 60) == 24);
	CHECK(scale_swr_ticks(9.9, 60) == 60);
}

static void test_scope_labels(void)
{
	char t[32];

	scale_axis_text(14020000, 20000, t, sizeof(t));
	check_text(t, "14.02");
	scale_axis_text(7012500, 12500, t, sizeof(t));
	check_text(t, "7.0125");
	scale_axis_text(7025000, 12500, t, sizeof(t));
	check_text(t, "7.025");
	scale_axis_text(1296100000, 50000, t, sizeof(t));
	check_text(t, "1296.10");

	scale_ref_text(0, t, sizeof(t));
	check_text(t, "+/-0.0 dB");
	scale_ref_text(5, t, sizeof(t));
	check_text(t, "+0.5 dB");
	scale_ref_text(-125, t, sizeof(t));
	check_text(t, "-12.5 dB");

	CHECK(scale_wf_level(0, 200, 10) == 0);
	CHECK(scale_wf_level(200, 200, 10) == 255);
	CHECK(scale_wf_level(100, 200, 10) == 127);
	CHECK(scale_wf_level(100, 200, 5) == 255);	/* grid 5: full at half the amplitude */
	CHECK(scale_wf_level(50, 200, 5) == 127);
	CHECK(scale_wf_level(300, 200, 10) == 255);

	CHECK(scale_filter_centre("USB", 2400) == 1300);
	CHECK(scale_filter_centre("LSB", 2400) == -1300);
	CHECK(scale_filter_centre("CW", 500) == 0);
	CHECK(scale_filter_centre("USB", 0) == 0);

	{
		int lo = 0;
		int hi = 0;

		scale_passband("USB", 2400, &lo, &hi);
		CHECK(lo == 100 && hi == 2500);
		scale_passband("LSB", 2400, &lo, &hi);
		CHECK(lo == -2500 && hi == -100);
		scale_passband("AM", 0, &lo, &hi);
		CHECK(lo == -3000 && hi == 3000);
		scale_passband("WFM", 15000, &lo, &hi);
		CHECK(lo == -100000 && hi == 100000);
		scale_passband("CW", 250, &lo, &hi);
		CHECK(lo == -125 && hi == 125);
	}
}

static void test_parse_mhz(void)
{
	uint64_t hz = 0;

	CHECK(scale_parse_mhz("14.350", &hz) && hz == 14350000);
	CHECK(scale_parse_mhz("7", &hz) && hz == 7000000);
	CHECK(scale_parse_mhz(" 0.475 ", &hz) && hz == 475000);
	CHECK(scale_parse_mhz("1296.1234567", &hz) && hz == 1296123456);
	CHECK(scale_parse_mhz(".5", &hz) && hz == 500000);
	CHECK(!scale_parse_mhz("", &hz));
	CHECK(!scale_parse_mhz("14.3a", &hz));
	CHECK(!scale_parse_mhz("abc", &hz));
	CHECK(!scale_parse_mhz(".", &hz));
}

//
// Arc meter Po: the full scale and watts from the band's power in the rig file
//

static void test_po_arc(void)
{
	static struct rig_def d;
	char err[256];

	CHECK(rigfile_load(&d, "third_party/libx6100_app/rigs/IC-7610.rig", err, sizeof(err)) == 0);
	CHECK(scale_po_full_w(&d, 14074000) == 100.0);
	CHECK(scale_po_watts(&d, 14074000, 50.0) == 50.0);
	// 630 m has no power: the full scale from the Po table
	CHECK(scale_po_full_w(&d, 475000) == 100.0 || scale_po_full_w(&d, 475000) == 200.0);
	CHECK(rigfile_load(&d, "third_party/libx6100_app/rigs/IC-785x.rig", err, sizeof(err)) == 0);
	CHECK(scale_po_full_w(&d, 14074000) == 200.0);
	CHECK(scale_po_full_w(NULL, 14074000) == 10.0);
	CHECK(scale_po_watts(NULL, 14074000, 5.0) == 5.0);

	// The RF POWER setting in W: 785x 200 W, half; a quarter in AM; IC-9700 per band
	CHECK(rigfile_load(&d, "third_party/libx6100_app/rigs/IC-785x.rig", err, sizeof(err)) == 0);
	CHECK(fabs(scale_rf_power_w(&d, 14074000, 128, false) - 100.4) < 0.1);
	CHECK(fabs(scale_rf_power_w(&d, 14074000, 255, true) - 50.0) < 0.1);
	CHECK(rigfile_load(&d, "third_party/libx6100_app/rigs/IC-9700.rig", err, sizeof(err)) == 0);
	CHECK(fabs(scale_rf_power_w(&d, 145000000, 255, false) - 100.0) < 0.1);
	CHECK(fabs(scale_rf_power_w(&d, 1296000000, 255, false) - 10.0) < 0.1);
	CHECK(scale_rf_power_w(NULL, 14074000, 255, false) == 0.0);

	// IC-705: 10 W on external power, 5 W on its battery or charger (Vd under 10 V)
	CHECK(rigfile_load(&d, "third_party/libx6100_app/rigs/IC-705.rig", err, sizeof(err)) == 0);
	scale_set_supply(true, 13.8);
	CHECK(scale_po_full_w(&d, 14074000) == 10.0);
	CHECK(fabs(scale_rf_power_w(&d, 14074000, 255, false) - 10.0) < 0.1);
	scale_set_supply(true, 8.2);
	CHECK(scale_po_full_w(&d, 14074000) == 5.0);
	CHECK(fabs(scale_rf_power_w(&d, 14074000, 255, false) - 5.0) < 0.1);
	scale_set_supply(false, 0.0);
}

//
// Scope rows: a trailing run of zero bins is missing data, a short one is not
//

static void test_scope_data_len(void)
{
	uint8_t b[475];

	memset(b, 40, sizeof(b));
	CHECK(scale_scope_data_len(b, sizeof(b)) == 475);
	memset(b + 433, 0, 475 - 433);
	CHECK(scale_scope_data_len(b, sizeof(b)) == 433);
	memset(b, 40, sizeof(b));
	memset(b + 470, 0, 5);
	CHECK(scale_scope_data_len(b, sizeof(b)) == 475);	/* 5 < 2 % of 475: a quiet edge */
	memset(b, 0, sizeof(b));
	CHECK(scale_scope_data_len(b, sizeof(b)) == 475);		/* all zero: quiet, not missing */
	CHECK(scale_scope_data_len(b, 2) == 2);			/* too short to tell */
	CHECK(scale_scope_data_len(b, 0) == 0);
}

// The clock: ISO 8601, UTC and local time with its offset (POSIX TZ strings, no
// time zone files needed)
static void test_clock(void)
{
	char t[96];

	setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 1);
	tzset();
	scale_clock_text((time_t)1795965105, t, sizeof(t));	/* 2026-11-29 15:11:45 UTC */
	CHECK(strcmp(t, "UTC 2026-11-29T15:11:45Z LT 2026-11-29T16:11:45+01:00") == 0);
	scale_clock_text((time_t)1782745905, t, sizeof(t));	/* 2026-06-29 15:11:45 UTC: summer */
	CHECK(strcmp(t, "UTC 2026-06-29T15:11:45Z LT 2026-06-29T17:11:45+02:00") == 0);
	setenv("TZ", "<-0330>3:30", 1);	/* west of UTC, half an hour */
	tzset();
	scale_clock_text((time_t)1795965105, t, sizeof(t));
	CHECK(strcmp(t, "UTC 2026-11-29T15:11:45Z LT 2026-11-29T11:41:45-03:30") == 0);
	unsetenv("TZ");
	tzset();
}

// The network figures in fields of fixed width (the same length whatever the values,
// up to 4 / 3 / 5 / 7 digits); unknown ones as ---
static void test_net(void)
{
	char t[96];
	char u[96];

	scale_net_text(152, 3, 1234u, 0u, t, sizeof(t));
	CHECK(strcmp(t, "latency  152 ms | rtt   3 ms | loss     0 /    1234") == 0);
	scale_net_text(0, -1, 0u, 0u, u, sizeof(u));
	CHECK(strcmp(u, "latency  --- ms | rtt --- ms | loss     0 /       0") == 0);
	CHECK(strlen(t) == strlen(u));
	scale_net_text(1500, 250, 4321000u, 12345u, u, sizeof(u));
	CHECK(strcmp(u, "latency 1500 ms | rtt 250 ms | loss 12345 / 4321000") == 0);
	CHECK(strlen(t) == strlen(u));
}

int main(void)
{
	test_freq();
	test_step();
	test_s_meter();
	test_scope();
	test_tx_meters();
	test_scope_labels();
	test_parse_mhz();
	test_po_arc();
	test_scope_data_len();
	test_clock();
	test_net();

	if (G_FAILS != 0) {
		fprintf(stderr, "test_scale: %d failed\n", G_FAILS);
		return EXIT_FAILURE;
	}
	printf("test_scale: ok\n");
	return EXIT_SUCCESS;
}
