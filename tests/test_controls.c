// SPDX-License-Identifier: GPL-3.0-or-later
//
// The main window's controls: value per receiver or once, stepping, LCD text,
// mode and band keys. The IC-7610 rig file for the rig's lists.
//

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app/controls.h"
#include "core/rigfile.h"

#define C_RIG_FILE	"third_party/libx6100_app/rigs/IC-7610.rig"

static int G_FAILS;
static struct rig_def G_DEF;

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

static void set(struct radio_value *v, int value)
{
	v->valid = true;
	v->value = value;
}

static void test_values(void)
{
	struct radio_state st;
	int v = -1;

	memset(&st, 0, sizeof(st));
	st.receivers = 2;
	set(&st.rx_selected, 0);

	// Per receiver: each its own
	set(&st.rx[0].af_gain, 128);
	set(&st.rx[1].af_gain, 64);
	set(&st.af_gain, 64);
	CHECK(ctl_get(&st, CTL_AF, 0, &v) && v == 128);
	CHECK(ctl_get(&st, CTL_AF, 1, &v) && v == 64);

	// Not answered per receiver yet on a two-receiver rig: unknown, not the single field
	// (whichever receiver answered last)
	set(&st.noise_blanker, 1);
	CHECK(!ctl_get(&st, CTL_NB, 0, &v));
	CHECK(!ctl_get(&st, CTL_NB, 1, &v));

	// A one-receiver rig: the single field
	st.receivers = 1;
	CHECK(ctl_get(&st, CTL_NB, 0, &v) && v == 1);
	st.receivers = 2;

	// Once for the rig: the same for both
	set(&st.dual_watch, 1);
	CHECK(ctl_get(&st, CTL_DUAL_W, 0, &v) && v == 1);
	CHECK(ctl_get(&st, CTL_DUAL_W, 1, &v) && v == 1);
	CHECK(!ctl_get(&st, CTL_SPLIT, 0, &v));

	CHECK(ctl_per_receiver(CTL_AF) && !ctl_per_receiver(CTL_RF_POWER));
	CHECK(strcmp(ctl_type(CTL_TPF), "Twin Peak Filter") == 0);
	CHECK(ctl_style(CTL_SQL) == CTL_LEVEL && ctl_style(CTL_ATT) == CTL_CYCLE);
}

static void test_next(void)
{
	struct radio_state st;
	int v = -1;

	memset(&st, 0, sizeof(st));
	st.receivers = 2;

	// Switches flip; unknown counts as off
	CHECK(ctl_next(&st, &G_DEF, CTL_NR, 0, &v) && v == 1);
	set(&st.rx[0].noise_reduction, 1);
	CHECK(ctl_next(&st, &G_DEF, CTL_NR, 0, &v) && v == 0);

	// ATT: OFF, 6, 12, 18 and round (the rig file lists 3 dB steps to 45)
	CHECK(ctl_next(&st, &G_DEF, CTL_ATT, 1, &v) && v == 6);
	set(&st.rx[1].attenuator, 12);
	CHECK(ctl_next(&st, &G_DEF, CTL_ATT, 1, &v) && v == 18);
	set(&st.rx[1].attenuator, 18);
	CHECK(ctl_next(&st, &G_DEF, CTL_ATT, 1, &v) && v == 0);
	set(&st.rx[1].attenuator, 9);	/* set on the rig: back to the start of the key */
	CHECK(ctl_next(&st, &G_DEF, CTL_ATT, 1, &v) && v == 0);

	// SPLIT: on is 01; with DUP- (11) or simplex (10) on the key turns split on, not off
	CHECK(ctl_next(&st, &G_DEF, CTL_SPLIT, 0, &v) && v == 1);
	set(&st.split, 1);
	CHECK(ctl_next(&st, &G_DEF, CTL_SPLIT, 0, &v) && v == 0);
	set(&st.split, 0x11);
	CHECK(ctl_next(&st, &G_DEF, CTL_SPLIT, 0, &v) && v == 1);
	set(&st.split, 0x10);
	CHECK(ctl_next(&st, &G_DEF, CTL_SPLIT, 0, &v) && v == 1);

	// BK-IN: OFF, SEMI, FULL on the IC-7610 (Max 2); OFF, SEMI where the file says Max 1 (IC-7300):
	// FULL was refused there and the key stuck on SEMI
	CHECK(ctl_next(&st, &G_DEF, CTL_BKIN, 0, &v) && v == 1);
	set(&st.break_in, 1);
	CHECK(ctl_next(&st, &G_DEF, CTL_BKIN, 0, &v) && v == 2);
	set(&st.break_in, 2);
	CHECK(ctl_next(&st, &G_DEF, CTL_BKIN, 0, &v) && v == 0);
	{
		static struct rig_def d73;
		char err[128];

		CHECK(rigfile_load(&d73, "third_party/libx6100_app/rigs/IC-7300.rig", err, sizeof(err)) == 0);
		set(&st.break_in, 1);
		CHECK(ctl_next(&st, &d73, CTL_BKIN, 0, &v) && v == 0);
		set(&st.break_in, 0);
		CHECK(ctl_next(&st, &d73, CTL_BKIN, 0, &v) && v == 1);
		set(&st.break_in, 2);	/* FULL set on the rig: OFF next */
		CHECK(ctl_next(&st, &d73, CTL_BKIN, 0, &v) && v == 0);

		// The IC-9700 has OFF, BK-IN and F-BKIN (its file raised to Max 2)
		CHECK(rigfile_load(&d73, "third_party/libx6100_app/rigs/IC-9700.rig", err, sizeof(err)) == 0);
		set(&st.break_in, 1);
		CHECK(ctl_next(&st, &d73, CTL_BKIN, 0, &v) && v == 2);
		set(&st.break_in, 0);

		// ANT through every antenna (2026-12-12): ANT1-4 on the 785x and 7760, ANT1 / 2
		// on the 7610; RX-ANT on / off
		CHECK(rigfile_load(&d73, "third_party/libx6100_app/rigs/IC-785x.rig", err, sizeof(err)) == 0);
		set(&st.rx[0].antenna, 2);
		CHECK(ctl_next(&st, &d73, CTL_ANT, 0, &v) && v == 3);
		set(&st.rx[0].antenna, 3);
		CHECK(ctl_next(&st, &d73, CTL_ANT, 0, &v) && v == 0);
		CHECK(rigfile_load(&d73, "third_party/libx6100_app/rigs/IC-7760.rig", err, sizeof(err)) == 0);
		set(&st.rx[0].antenna, 1);
		CHECK(ctl_next(&st, &d73, CTL_ANT, 0, &v) && v == 2);
		CHECK(rigfile_load(&d73, "third_party/libx6100_app/rigs/IC-7610.rig", err, sizeof(err)) == 0);
		CHECK(ctl_next(&st, &d73, CTL_ANT, 0, &v) && v == 0);
		set(&st.rx[0].antenna_rx, 0);
		CHECK(ctl_next(&st, &d73, CTL_RX_ANT, 0, &v) && v == 1);
		set(&st.rx[0].antenna_rx, 1);
		CHECK(ctl_next(&st, &d73, CTL_RX_ANT, 0, &v) && v == 0);
		CHECK(strcmp(ctl_type(CTL_RX_ANT), "Antenna RX-ANT") == 0);

		// IC-785x ANT-RX I/O (16 53): OFF, A, B
		CHECK(rigfile_load(&d73, "third_party/libx6100_app/rigs/IC-785x.rig", err, sizeof(err)) == 0);
		set(&st.rx[0].rx_antenna, 1);
		CHECK(ctl_next(&st, &d73, CTL_RX_IO, 0, &v) && v == 2);
		set(&st.rx[0].rx_antenna, 2);
		CHECK(ctl_next(&st, &d73, CTL_RX_IO, 0, &v) && v == 0);
	}

	// ATT on a rig with other steps (X6100: 0 and 20 dB): its own list
	{
		struct rig_def x;

		memset(&x, 0, sizeof(x));
		x.n_attenuators = 2;
		x.attenuators[0].num = 0;
		x.attenuators[1].num = 20;
		set(&st.rx[1].attenuator, 0);
		CHECK(ctl_next(&st, &x, CTL_ATT, 1, &v) && v == 20);
		set(&st.rx[1].attenuator, 20);
		CHECK(ctl_next(&st, &x, CTL_ATT, 1, &v) && v == 0);
	}

	// P.AMP: the rig's OFF, PRE1, PRE2
	set(&st.rx[0].preamp, 1);
	CHECK(ctl_next(&st, &G_DEF, CTL_PREAMP, 0, &v) && v == 2);
	set(&st.rx[0].preamp, 2);
	CHECK(ctl_next(&st, &G_DEF, CTL_PREAMP, 0, &v) && v == 0);
	{
		// IC-9700: OFF and INT ON only (EXT ON / INT/EXT ON refused without an external
		// preamp: the key stuck on INT ON, 2026-12-12); EXT set on the rig: OFF next
		static struct rig_def d97p;
		char err[128];

		CHECK(rigfile_load(&d97p, "third_party/libx6100_app/rigs/IC-9700.rig", err, sizeof(err)) == 0);
		set(&st.rx[0].preamp, 0);
		CHECK(ctl_next(&st, &d97p, CTL_PREAMP, 0, &v) && v == 1);
		set(&st.rx[0].preamp, 1);
		CHECK(ctl_next(&st, &d97p, CTL_PREAMP, 0, &v) && v == 0);
		set(&st.rx[0].preamp, 3);
		CHECK(ctl_next(&st, &d97p, CTL_PREAMP, 0, &v) && v == 0);
	}

	// AGC: FAST, MID, SLOW; BK-IN and TBW three steps; ANT and MAIN / SUB two
	set(&st.rx[0].agc, 3);
	CHECK(ctl_next(&st, &G_DEF, CTL_AGC, 0, &v) && v == 1);
	set(&st.break_in, 2);
	CHECK(ctl_next(&st, &G_DEF, CTL_BKIN, 0, &v) && v == 0);
	CHECK(ctl_next(&st, &G_DEF, CTL_TBW, 0, &v) && v == 1);	/* unknown: from WIDE */
	set(&st.rx[1].antenna, 0);
	CHECK(ctl_next(&st, &G_DEF, CTL_ANT, 1, &v) && v == 1);

	// Levels and values have no press
	CHECK(!ctl_next(&st, &G_DEF, CTL_AF, 0, &v));
	CHECK(!ctl_next(&st, &G_DEF, CTL_RIT_HZ, 0, &v));
}

static void test_text(void)
{
	char t[32];

	ctl_att_text(0, t, sizeof(t));
	check_text(t, "ATT");
	ctl_att_text(12, t, sizeof(t));
	check_text(t, "ATT-12");
	ctl_preamp_text(2, t, sizeof(t));
	check_text(t, "P.AMP2");
	ctl_preamp_text(0, t, sizeof(t));
	check_text(t, "P.AMP");
	ctl_agc_text(3, t, sizeof(t));
	check_text(t, "AGC-SLOW");
	ctl_agc_text(1, t, sizeof(t));
	check_text(t, "AGC-FAST");
	ctl_bw_text(2400, t, sizeof(t));
	check_text(t, "BW 2.4k");
	ctl_bw_text(500, t, sizeof(t));
	check_text(t, "BW 500");
	ctl_shift_text(128, 128, t, sizeof(t));
	check_text(t, "SFT     0");
	ctl_shift_text(144, 144, t, sizeof(t));
	check_text(t, "SFT  +150");
	ctl_shift_text(0, 0, t, sizeof(t));
	check_text(t, "SFT -1200");
	ctl_tbw_text(1, t, sizeof(t));
	check_text(t, "TBW MID");
}

static void test_modes(void)
{
	CHECK(strcmp(ctl_mode_key("SSB", "USB", 14074000), "LSB") == 0);
	CHECK(strcmp(ctl_mode_key("SSB", "LSB", 14074000), "USB") == 0);
	CHECK(strcmp(ctl_mode_key("SSB", "CW", 7074000), "LSB") == 0);
	CHECK(strcmp(ctl_mode_key("SSB", "AM", 14074000), "USB") == 0);
	CHECK(strcmp(ctl_mode_key("CW", "CW", 7030000), "CW-R") == 0);
	CHECK(strcmp(ctl_mode_key("CW", "USB", 7030000), "CW") == 0);
	CHECK(strcmp(ctl_mode_key("RTTY", "RTTY", 7030000), "RTTY-R") == 0);
	CHECK(strcmp(ctl_mode_key("FM", "FM", 29600000), "FM") == 0);
	CHECK(ctl_mode_key("WFM", "FM", 29600000) == NULL);

	CHECK(ctl_mode_num(&G_DEF, "USB") == 1);
	CHECK(ctl_mode_num(&G_DEF, "PSK-R") >= 0);
	CHECK(ctl_mode_num(&G_DEF, "DV") == -1);
	CHECK(strcmp(ctl_mode_name(&G_DEF, 1), "USB") == 0);
	CHECK(strcmp(ctl_mode_name(&G_DEF, 3), "CW") == 0);
	CHECK(strcmp(ctl_mode_name(&G_DEF, 99), "") == 0);

	CHECK(ctl_next_filter(1) == 2 && ctl_next_filter(3) == 1 && ctl_next_filter(0) == 1);
	CHECK(ctl_band_default("7") == 7074000);
	CHECK(ctl_band_default("50") == 50313000);
	CHECK(ctl_band_default("GENE") == 9600000);
	CHECK(ctl_band_default("70") == 70154000);
	CHECK(ctl_band_default("1200") == 1296174000u);
	CHECK(ctl_band_default("2400") == 0);
	CHECK(strcmp(ctl_mode_key_of("USB"), "SSB") == 0);
	CHECK(strcmp(ctl_mode_key_of("CW-R"), "CW") == 0);
	CHECK(strcmp(ctl_mode_key_of("FM"), "FM") == 0);
	CHECK(strcmp(ctl_mode_key_of("DV"), "DV") == 0);
	CHECK(strcmp(ctl_mode_key("DV", "USB", 145000000), "DV") == 0);
	CHECK(ctl_mode_key_of("WFM") == NULL && ctl_mode_key_of(NULL) == NULL);
}

//
// TONE: the function per receiver from Repeater Tone / TSQL, the CTCSS steps
//

static void test_tone(void)
{
	struct radio_state st;
	char t[32];

	memset(&st, 0, sizeof(st));
	st.receivers = 2;
	CHECK(ctl_tone_func(&st, 1) == -1);
	set(&st.rx[1].tone, 0);
	set(&st.rx[1].tsql, 0);
	CHECK(ctl_tone_func(&st, 1) == 0);
	set(&st.rx[1].tone, 1);
	CHECK(ctl_tone_func(&st, 1) == 1);
	set(&st.rx[1].tsql, 1);
	CHECK(ctl_tone_func(&st, 1) == 2);
	CHECK(ctl_tone_func(&st, 0) == -1);
	CHECK(ctl_tone_func_next(0) == 1 && ctl_tone_func_next(1) == 2 && ctl_tone_func_next(2) == 0);
	CHECK(ctl_tone_func_next(-1) == 0);

	CHECK(ctl_ctcss_count() == 50);
	CHECK(ctl_ctcss(0) == 670 && ctl_ctcss(49) == 2541 && ctl_ctcss(50) == 0);
	CHECK(ctl_ctcss_step(885, 1) == 915);
	CHECK(ctl_ctcss_step(885, -1) == 854);
	CHECK(ctl_ctcss_step(880, 0) == 885);
	CHECK(ctl_ctcss_step(670, -3) == 670);
	CHECK(ctl_ctcss_step(2541, 2) == 2541);
	ctl_tone_text(885, t, sizeof(t));
	check_text(t, "88.5 Hz");
	ctl_tone_text(2541, t, sizeof(t));
	check_text(t, "254.1 Hz");
}

//
// BAND keys from the rig file: HF to 6 m on the IC-7610, VHF / UHF on the IC-9700,
// both on the IC-705, the HF keys with no rig
//

static void test_band_keys(void)
{
	static struct rig_def d;
	const char *k[20];
	char err[256];
	size_t n;

	n = ctl_band_keys(NULL, k, 20);
	CHECK(n == 11 && strcmp(k[0], "1.8") == 0 && strcmp(k[2], "5") == 0 && strcmp(k[10], "50") == 0);
	n = ctl_band_keys(&G_DEF, k, 20);
	CHECK(n == 11 && strcmp(k[2], "5") == 0 && strcmp(k[10], "50") == 0);	/* 60 m (2026-12-08) */
	CHECK(rigfile_load(&d, "third_party/libx6100_app/rigs/IC-9700.rig", err, sizeof(err)) == 0);
	n = ctl_band_keys(&d, k, 20);
	CHECK(n == 3 && strcmp(k[0], "144") == 0 && strcmp(k[2], "1200") == 0);
	CHECK(rigfile_load(&d, "third_party/libx6100_app/rigs/IC-705.rig", err, sizeof(err)) == 0);
	n = ctl_band_keys(&d, k, 20);
	CHECK(n == 15 && strcmp(k[2], "5") == 0 && strcmp(k[11], "70") == 0 &&	/* 60 m, 4 m, airband (2026-12-19) */
		strcmp(k[12], "AIR") == 0 && strcmp(k[13], "144") == 0 && strcmp(k[14], "430") == 0);
	CHECK(ctl_band_keys(&d, k, 4) == 4);
}

//
// TON/DSQ: the type's name and cycle, DTCS codes stepped with the polarity kept
//

static void test_tone_type(void)
{
	char t[16];

	CHECK(strcmp(ctl_tone_type_name(0), "") == 0 && strcmp(ctl_tone_type_name(3), "DTCS") == 0);
	CHECK(strcmp(ctl_tone_type_name(12), "TSQ ?") == 0);
	CHECK(ctl_tone_type_next(0) == 1 && ctl_tone_type_next(2) == 3 && ctl_tone_type_next(3) == 0);
	CHECK(ctl_tone_type_next(7) == 0);
	CHECK(ctl_dtcs_step(23, 1) == 25 && ctl_dtcs_step(2023, -1) == 2023 && ctl_dtcs_step(754, 1) == 754);
	CHECK(ctl_dtcs_step(1030, 0) == 1031);		/* off the list: the nearest */
	CHECK(ctl_dtcs_polarity_next(3023) == 23 && ctl_dtcs_polarity_next(23) == 1023);
	ctl_dtcs_text(2023, t, sizeof(t));
	check_text(t, "023 RN");
}

// ATT and P.AMP on the IC-7110 (libx6100_app addition 81, 2026-12-19): on 133 MHz OFF / 10 dB
// and OFF / P.AMP 1 (the rig refused 20 dB and P.AMP 2 there: the key stuck, OFF never came
// back); on 80 m OFF / 20 dB (10 dB refused there: SUB's ATT stuck) and OFF, P.AMP 1, P.AMP 2
static void test_band_steps(void)
{
	static struct rig_def def;
	struct radio_state st;
	char err[256];
	int v = -1;

	if (rigfile_load(&def, "third_party/libx6100_app/rigs/IC-7110.rig", err, sizeof(err)) != 0) {
		fprintf(stderr, "test_controls: IC-7110.rig: %s\n", err);
		G_FAILS++;
		return;
	}
	memset(&st, 0, sizeof(st));
	st.receivers = 1;
	set(&st.attenuator, 10);
	CHECK(ctl_next_at(&st, &def, CTL_ATT, 0, 133350000, &v) && v == 0);
	CHECK(ctl_next_at(&st, &def, CTL_ATT, 0, 3630000, &v) && v == 0);	/* not an HF step: OFF */
	set(&st.attenuator, 0);
	CHECK(ctl_next_at(&st, &def, CTL_ATT, 0, 133350000, &v) && v == 10);
	CHECK(ctl_next_at(&st, &def, CTL_ATT, 0, 3630000, &v) && v == 20);	/* HF: 20 dB only (SUB on 80 m) */
	set(&st.attenuator, 20);
	CHECK(ctl_next_at(&st, &def, CTL_ATT, 0, 3630000, &v) && v == 0);
	set(&st.preamp, 1);
	CHECK(ctl_next_at(&st, &def, CTL_PREAMP, 0, 133350000, &v) && v == 0);
	CHECK(ctl_next_at(&st, &def, CTL_PREAMP, 0, 3630000, &v) && v == 2);
	CHECK(ctl_next(&st, &def, CTL_PREAMP, 0, &v) && v == 2);	/* frequency not known: all */
}

int main(void)
{
	char err[256];

	if (rigfile_load(&G_DEF, C_RIG_FILE, err, sizeof(err)) != 0) {
		fprintf(stderr, "test_controls: %s: %s\n", C_RIG_FILE, err);
		return EXIT_FAILURE;
	}
	test_values();
	test_next();
	test_text();
	test_modes();
	test_tone();
	test_band_keys();
	test_tone_type();
	test_band_steps();

	if (G_FAILS != 0) {
		fprintf(stderr, "test_controls: %d failed\n", G_FAILS);
		return EXIT_FAILURE;
	}
	printf("test_controls: ok\n");
	return EXIT_SUCCESS;
}
