// SPDX-License-Identifier: GPL-3.0-or-later
//
// The main window's controls: rig file command, value field, stepping and text.
//

#include "app/controls.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/rig.h"

//
// Table: rx_off / st_off are offsetof + 1 into struct radio_rx / struct radio_state,
// 0 where there is none
//

#define RX(m) (offsetof(struct radio_rx, m) + 1)
#define ST(m) (offsetof(struct radio_state, m) + 1)

struct ctl_def {
	const char *type;
	enum ctl_style style;
	size_t rx_off;
	size_t st_off;
};

static const struct ctl_def C_CTLS[CTL_COUNT] = {
	[CTL_PREAMP] = { "Preamp Status", CTL_CYCLE, RX(preamp), ST(preamp) },
	[CTL_ATT] = { "Attenuator Status", CTL_CYCLE, RX(attenuator), ST(attenuator) },
	[CTL_AGC] = { "AGC Status", CTL_CYCLE, RX(agc), ST(agc) },
	[CTL_NB] = { "Noise Blanker", CTL_SWITCH, RX(noise_blanker), ST(noise_blanker) },
	[CTL_NR] = { "Noise Reduction", CTL_SWITCH, RX(noise_reduction), ST(noise_reduction) },
	[CTL_IP_PLUS] = { "IP Plus Status", CTL_SWITCH, RX(ip_plus), ST(ip_plus) },
	[CTL_ANT] = { "Antenna", CTL_CYCLE, RX(antenna), ST(antenna) },
	[CTL_RX_ANT] = { RIG_RX_ANT, CTL_SWITCH, RX(antenna_rx), ST(antenna_rx) },
	[CTL_RX_IO] = { "RX Antenna", CTL_CYCLE, RX(rx_antenna), ST(rx_antenna) },
	[CTL_RF_GAIN] = { "RF Gain", CTL_LEVEL, RX(rf_gain), ST(rf_gain) },
	[CTL_SQL] = { "Squelch", CTL_LEVEL, RX(squelch), ST(squelch) },
	[CTL_AF] = { "AF Gain", CTL_LEVEL, RX(af_gain), ST(af_gain) },
	[CTL_MUTE] = { "AF Mute Status", CTL_SWITCH, RX(af_mute), ST(af_mute) },
	[CTL_PBT_INNER] = { "PBT Inner", CTL_LEVEL, RX(pbt_inner), ST(pbt_inner) },
	[CTL_PBT_OUTER] = { "PBT Outer", CTL_LEVEL, RX(pbt_outer), ST(pbt_outer) },
	[CTL_NOTCH] = { "Manual Notch", CTL_SWITCH, RX(manual_notch), ST(manual_notch) },
	[CTL_AUTO_NOTCH] = { "Auto Notch", CTL_SWITCH, RX(auto_notch), ST(auto_notch) },
	[CTL_APF] = { "Audio Peak Filter", CTL_SWITCH, RX(apf), ST(apf) },
	[CTL_TPF] = { "Twin Peak Filter", CTL_SWITCH, RX(twin_peak), ST(twin_peak) },
	[CTL_DIGISEL] = { "DIGI-Sel Status", CTL_SWITCH, RX(digisel), ST(digisel) },
	[CTL_VSC] = { "VSC Status", CTL_SWITCH, RX(vsc), ST(vsc) },
	[CTL_TONE] = { "Repeater Tone", CTL_SWITCH, RX(tone), ST(tone) },
	[CTL_TSQL] = { "Repeater TSQL", CTL_SWITCH, RX(tsql), ST(tsql) },
	[CTL_TONE_FREQ] = { "Tone Frequency", CTL_VALUE, RX(tone_freq), ST(tone_freq) },
	[CTL_TSQL_FREQ] = { "TSQL Frequency", CTL_VALUE, RX(tsql_freq), ST(tsql_freq) },
	[CTL_TONE_TYPE] = { "Tone Squelch Type", CTL_VALUE, RX(tone_type), ST(tone_type) },
	[CTL_DTCS] = { "DTCS Code/Polarity", CTL_VALUE, RX(dtcs), ST(dtcs) },

	[CTL_NOTCH_POS] = { "Notch Filter", CTL_LEVEL, 0, ST(notch_pos) },
	[CTL_RF_POWER] = { "RF Power", CTL_LEVEL, 0, ST(rf_power) },
	[CTL_CW_PITCH] = { "CW Pitch", CTL_VALUE, 0, ST(cw_pitch) },
	[CTL_TUNER] = { "Tuner/ATU Status", CTL_SWITCH, 0, ST(tuner) },
	[CTL_MONI] = { "Monitor Status", CTL_SWITCH, 0, ST(monitor) },
	[CTL_BKIN] = { "Break-In Status", CTL_CYCLE, 0, ST(break_in) },
	[CTL_COMP] = { "Compressor Status", CTL_SWITCH, 0, ST(compressor) },
	[CTL_TBW] = { "SSB TX Bandwidth", CTL_CYCLE, 0, ST(ssb_tx_bw) },
	[CTL_DUAL_W] = { "VFO Dual Watch", CTL_SWITCH, 0, ST(dual_watch) },
	[CTL_SPLIT] = { "Split/Duplex", CTL_SWITCH, 0, ST(split) },
	[CTL_XFC] = { "XFC Status", CTL_SWITCH, 0, ST(xfc) },
	[CTL_RIT] = { "RIT Status", CTL_SWITCH, 0, ST(rit_on) },
	[CTL_DTX] = { "RIT TX Status", CTL_SWITCH, 0, ST(rit_tx) },
	[CTL_RIT_HZ] = { "RIT Frequency", CTL_VALUE, 0, ST(rit_hz) },
	[CTL_SELECT] = { "VFO Main/Sub Band", CTL_CYCLE, 0, ST(rx_selected) },
	[CTL_MIC_GAIN] = { "Mic Gain", CTL_LEVEL, 0, ST(mic_gain) },
	[CTL_KEY_SPEED] = { "Key Speed", CTL_VALUE, 0, ST(key_speed) },

	[CTL_NR_LEVEL] = { "NR Level", CTL_LEVEL, RX(nr_level), ST(nr_level) },
	[CTL_NB_LEVEL] = { "NB Level", CTL_LEVEL, RX(nb_level), ST(nb_level) },
	[CTL_APF_LEVEL] = { "APF Type Level", CTL_LEVEL, RX(apf_level), ST(apf_level) },
	[CTL_DIGISEL_SHIFT] = { "DIGI-SEL Shift", CTL_LEVEL, RX(digisel_shift), ST(digisel_shift) },
	[CTL_FILTER_SHAPE] = { "Filter Shape", CTL_SWITCH, RX(filter_shape), ST(filter_shape) },
	[CTL_COMP_LEVEL] = { "Compressor Level", CTL_LEVEL, 0, ST(comp_level) },
	[CTL_MONI_GAIN] = { "Monitor Gain", CTL_LEVEL, 0, ST(monitor_gain) },
	[CTL_VOX_GAIN] = { "Vox Gain", CTL_LEVEL, 0, ST(vox_gain) },
	[CTL_ANTI_VOX] = { "Anti-Vox Gain", CTL_LEVEL, 0, ST(anti_vox) },
};

const char *ctl_type(enum ctl_id id)
{
	return id < CTL_COUNT ? C_CTLS[id].type : "";
}

enum ctl_style ctl_style(enum ctl_id id)
{
	return id < CTL_COUNT ? C_CTLS[id].style : CTL_SWITCH;
}

bool ctl_per_receiver(enum ctl_id id)
{
	return id < CTL_COUNT && C_CTLS[id].rx_off != 0;
}

//
// State
//

static const struct radio_value *value_at(const void *base, size_t off)
{
	return (const struct radio_value *)(const void *)((const uint8_t *)base + off - 1);
}

bool ctl_get(const struct radio_state *st, enum ctl_id id, int rx, int *value)
{
	const struct ctl_def *c;
	const struct radio_value *v = NULL;

	if (id >= CTL_COUNT)
		return false;
	c = &C_CTLS[id];
	if (c->rx_off != 0 && rx >= 0 && rx < RADIO_MAX_RX) {
		v = value_at(&st->rx[rx], c->rx_off);
		if (!v->valid)
			v = NULL;
	}
	// The single field: for a control kept once, and on a one-receiver rig. Not for a
	// receiver of a two-receiver rig: it holds whichever receiver answered last (a
	// P.AMP press on SUB stepped on from MAIN's preamp)
	if (v == NULL && c->st_off != 0 && (c->rx_off == 0 || st->receivers < 2))
		v = value_at(st, c->st_off);
	if (v == NULL || !v->valid)
		return false;
	*value = v->value;
	return true;
}

// The next value of a list after cur (the first one when cur is not in it)
static int next_in(const int *list, size_t n, int cur)
{
	for (size_t i = 0; i < n; i++) {
		if (list[i] == cur)
			return list[(i + 1) % n];
	}
	return list[0];
}

static bool listed(const struct rig_named *list, size_t n, int num)
{
	for (size_t i = 0; i < n; i++) {
		if (list[i].num == num)
			return true;
	}
	return false;
}

bool ctl_next(const struct radio_state *st, const struct rig_def *def, enum ctl_id id, int rx, int *next)
{
	return ctl_next_at(st, def, id, rx, 0, next);
}

bool ctl_next_at(const struct radio_state *st, const struct rig_def *def, enum ctl_id id, int rx, uint64_t hz,
	int *next)
{
	int cur = 0;
	const bool have = ctl_get(st, id, rx, &cur);

	switch (id) {
	case CTL_ATT: {
		// OFF, 6, 12, 18 dB as the rig's ATT key, those the rig file lists. A rig with
		// other steps (X6100: 0 and 20 dB) steps through its own list: with only OFF of
		// the four left the key did nothing (2026-11-29). Only the steps of this band
		// (libx6100_app addition 81, 2026-12-19: the IC-7110 on 133 MHz refused 20 dB,
		// the key stuck on 10 and OFF never came back)
		static const int C_STEPS[] = { 0, 6, 12, 18 };
		struct rig_named steps[RIG_MAX_SIMPLE];
		const size_t n_steps = def != NULL ? rigfile_attenuators_at(def, hz, steps) : 0;
		int list[RIG_MAX_SIMPLE];
		size_t n = 0;

		for (size_t i = 0; i < 4; i++) {
			if (def == NULL || def->n_attenuators == 0 || listed(steps, n_steps, C_STEPS[i]))
				list[n++] = C_STEPS[i];
		}
		if (n < 2 && def != NULL) {
			n = 0;
			for (size_t i = 0; i < n_steps; i++)
				list[n++] = steps[i].num;
		}
		if (n < 2)
			return false;
		*next = next_in(list, n, have ? cur : 0);
		return true;
	}
	case CTL_PREAMP: {
		struct rig_named steps[RIG_MAX_SIMPLE];
		size_t n_steps;
		int list[RIG_MAX_SIMPLE];
		size_t n = 0;

		if (def == NULL || def->n_preamps == 0) {
			*next = have && cur != 0 ? 0 : 1;
			return true;
		}
		// Not the external preamp settings (IC-9700: EXT ON, INT/EXT ON): the rig refuses them
		// without one fitted, and from INT ON the key stuck there (2026-12-12). OFF and the
		// internal one; EXT set on the rig: OFF next. Only those of this band (addition 81:
		// P.AMP 2 on HF / 50 MHz only on the IC-7110 and IC-705)
		n_steps = rigfile_preamps_at(def, hz, steps);
		for (size_t i = 0; i < n_steps; i++)
			if (strstr(steps[i].name, "EXT") == NULL || strstr(steps[i].name, "OFF") != NULL)
				list[n++] = steps[i].num;
		if (n < 2)
			return false;
		*next = next_in(list, n, have ? cur : 0);
		return true;
	}
	case CTL_AGC: {
		static const int C_AGC[] = { 1, 2, 3 };	/* FAST, MID, SLOW */

		*next = next_in(C_AGC, 3, have ? cur : 3);
		return true;
	}
	case CTL_BKIN: {
		// OFF, SEMI, FULL up to the rig file's Max: the IC-9700, 7300, 905 and others
		// list 0-1, the core refused FULL (2) and the key stuck on SEMI (2026-12-11)
		static const int C_THREE[] = { 0, 1, 2 };
		const struct rig_cmd *c = def != NULL ? rigfile_cmd(def, "Break-In Status") : NULL;
		const size_t n = c != NULL && c->max == 1 ? 2 : 3;

		*next = next_in(C_THREE, n, have ? cur : 0);	/* FULL set on the rig: OFF next */
		return true;
	}
	case CTL_TBW: {
		static const int C_THREE[] = { 0, 1, 2 };

		*next = next_in(C_THREE, 3, have ? cur : 0);
		return true;
	}
	case CTL_SPLIT:
		// SPLIT on is 01; the duplex values (10 simplex, 11 DUP-, 12 DUP+) are no split:
		// with DUP- on the key sent split off and nothing changed (IC-9700, 2026-11-29)
		*next = have && cur != 0 && cur < 0x10 ? 0 : 1;
		return true;
	case CTL_ANT: {
		// ANT1 ... as many as the rig has (2026-12-12: IC-785x and 7760 ANT1-4; the key
		// only went ANT1 / ANT2)
		const struct rig_cmd *c = def != NULL ? rigfile_cmd(def, "Antenna") : NULL;
		const int last = c != NULL && c->max > 0 ? c->max : 1;

		*next = have && cur >= 0 && cur < last ? cur + 1 : 0;
		return true;
	}
	case CTL_RX_IO: {
		// OFF, A, B (IC-785x: 16 53, the rig file's Max 2)
		const struct rig_cmd *c = def != NULL ? rigfile_cmd(def, "RX Antenna") : NULL;
		const int last = c != NULL && c->max > 0 ? c->max : 1;

		*next = have && cur >= 0 && cur < last ? cur + 1 : 0;
		return true;
	}
	case CTL_RX_ANT:
	case CTL_SELECT:
		*next = have && cur != 0 ? 0 : 1;
		return true;
	default:
		break;
	}
	if (ctl_style(id) != CTL_SWITCH)
		return false;
	*next = have && cur != 0 ? 0 : 1;
	return true;
}

//
// LCD text
//

void ctl_att_text(int db, char *out, size_t size)
{
	if (db <= 0)
		snprintf(out, size, "ATT");
	else
		snprintf(out, size, "ATT-%d", db);
}

void ctl_preamp_text(int n, char *out, size_t size)
{
	if (n <= 0)
		snprintf(out, size, "P.AMP");
	else
		snprintf(out, size, "P.AMP%d", n);
}

void ctl_agc_text(int agc, char *out, size_t size)
{
	static const char *const C_NAMES[] = { "AGC-OFF", "AGC-FAST", "AGC-MID", "AGC-SLOW" };

	snprintf(out, size, "%s", agc >= 0 && agc <= 3 ? C_NAMES[agc] : "AGC");
}

void ctl_bw_text(int hz, char *out, size_t size)
{
	if (hz >= 1000)
		snprintf(out, size, "BW %d.%dk", hz / 1000, (hz % 1000) / 100);
	else
		snprintf(out, size, "BW %d", hz);
}

void ctl_shift_text(int inner, int outer, char *out, size_t size)
{
	// The passband shift of the twin PBT: their mean off the centre (128), about
	// 1.2 kHz either way at the ends, shown in 50 Hz steps
	const int off = (inner + outer) / 2 - 128;
	int hz = off * 1200 / 128;

	hz = (hz >= 0 ? hz + 25 : hz - 25) / 50 * 50;
	if (hz == 0)
		snprintf(out, size, "SFT     0");
	else
		snprintf(out, size, "SFT %+5d", hz);
}

void ctl_tbw_text(int tbw, char *out, size_t size)
{
	static const char *const C_NAMES[] = { "TBW WIDE", "TBW MID", "TBW NAR" };

	snprintf(out, size, "%s", tbw >= 0 && tbw <= 2 ? C_NAMES[tbw] : "TBW");
}

//
// TONE
//

// The 50 CTCSS tones of the IC-7610 (and 785x / 7760), tenths of a Hz
static const int C_CTCSS[] = {
	670, 693, 719, 744, 770, 797, 825, 854, 885, 915, 948, 974, 1000, 1035, 1072, 1109, 1148,
	1188, 1230, 1273, 1318, 1365, 1413, 1462, 1514, 1567, 1598, 1622, 1655, 1679, 1713, 1738,
	1773, 1799, 1835, 1862, 1899, 1928, 1966, 1995, 2035, 2065, 2107, 2181, 2257, 2291, 2336,
	2418, 2503, 2541,
};

int ctl_tone_func(const struct radio_state *st, int rx)
{
	int tone;
	int tsql;

	if (!ctl_get(st, CTL_TONE, rx, &tone) || !ctl_get(st, CTL_TSQL, rx, &tsql))
		return -1;
	if (tsql != 0)
		return 2;
	return tone != 0 ? 1 : 0;
}

int ctl_tone_func_next(int func)
{
	return func == 0 ? 1 : func == 1 ? 2 : 0;
}

size_t ctl_ctcss_count(void)
{
	return sizeof(C_CTCSS) / sizeof(C_CTCSS[0]);
}

int ctl_ctcss(size_t i)
{
	return i < ctl_ctcss_count() ? C_CTCSS[i] : 0;
}

int ctl_ctcss_step(int tenths, int steps)
{
	size_t near = 0;
	long i;

	// The nearest tone (a rig may hold one off the list), then steps on from it
	for (size_t k = 1; k < ctl_ctcss_count(); k++) {
		if (abs(C_CTCSS[k] - tenths) < abs(C_CTCSS[near] - tenths))
			near = k;
	}
	i = (long)near + steps;
	if (i < 0)
		i = 0;
	if (i >= (long)ctl_ctcss_count())
		i = (long)ctl_ctcss_count() - 1;
	return C_CTCSS[i];
}

void ctl_tone_text(int tenths, char *out, size_t size)
{
	snprintf(out, size, "%d.%d Hz", tenths / 10, tenths % 10);
}

//
// TON/DSQ: Tone Squelch Type and DTCS
//

const char *ctl_tone_type_name(int type)
{
	// 16 5D on the IC-705 / IC-9700 (4 and 5 unused there)
	static const char *const C_NAMES[] = {
		"", "TONE", "TSQL", "DTCS", "TSQ 4", "TSQ 5", "DTCS(T)", "T/DTCS", "D/TSQL", "T/TSQL",
	};

	return type >= 0 && type < (int)(sizeof(C_NAMES) / sizeof(C_NAMES[0])) ? C_NAMES[type] : "TSQ ?";
}

int ctl_tone_type_next(int type)
{
	return type == 0 ? 1 : type == 1 ? 2 : type == 2 ? 3 : 0;
}

// The 104 DTCS codes
static const int C_DTCS[] = {
	23, 25, 26, 31, 32, 36, 43, 47, 51, 53, 54, 65, 71, 72, 73, 74, 114, 115, 116, 122, 125, 131,
	132, 134, 143, 145, 152, 155, 156, 162, 165, 172, 174, 205, 212, 223, 225, 226, 243, 244, 245,
	246, 251, 252, 255, 261, 263, 265, 266, 271, 274, 306, 311, 315, 325, 331, 332, 343, 346, 351,
	356, 364, 365, 371, 411, 412, 413, 423, 431, 432, 445, 446, 452, 454, 455, 462, 464, 465, 466,
	503, 506, 516, 523, 526, 532, 546, 565, 606, 612, 624, 627, 631, 632, 654, 662, 664, 703, 712,
	723, 731, 732, 734, 743, 754,
};

int ctl_dtcs_step(int value, int steps)
{
	const int n = (int)(sizeof(C_DTCS) / sizeof(C_DTCS[0]));
	const int pol = value / 1000;
	const int code = value % 1000;
	int k = 0;

	// The nearest code (a rig may hold one off the list), then steps on from it
	for (int i = 1; i < n; i++) {
		if (abs(C_DTCS[i] - code) < abs(C_DTCS[k] - code))
			k = i;
	}
	k += steps;
	k = k < 0 ? 0 : k >= n ? n - 1 : k;
	return pol * 1000 + C_DTCS[k];
}

int ctl_dtcs_polarity_next(int value)
{
	return ((value / 1000 + 1) % 4) * 1000 + value % 1000;
}

void ctl_dtcs_text(int value, char *out, size_t size)
{
	static const char *const C_POL[] = { "NN", "NR", "RN", "RR" };
	const int pol = value / 1000;

	snprintf(out, size, "%03d %s", value % 1000, pol >= 0 && pol < 4 ? C_POL[pol] : "??");
}

//
// Modes and bands
//

const char *ctl_mode_key(const char *key, const char *current, uint64_t hz)
{
	static const struct {
		const char *key;
		const char *a;
		const char *b;
	} C_KEYS[] = {
		{ "CW", "CW", "CW-R" }, { "RTTY", "RTTY", "RTTY-R" }, { "PSK", "PSK", "PSK-R" },
		{ "AM", "AM", "AM" }, { "FM", "FM", "FM" }, { "DV", "DV", "DV" },
	};

	if (strcmp(key, "SSB") == 0) {
		if (current != NULL && strcmp(current, "USB") == 0)
			return "LSB";
		if (current != NULL && strcmp(current, "LSB") == 0)
			return "USB";
		return hz != 0 && hz < 10000000u ? "LSB" : "USB";	/* below 10 MHz LSB, as the rig */
	}
	for (size_t i = 0; i < sizeof(C_KEYS) / sizeof(C_KEYS[0]); i++) {
		if (strcmp(key, C_KEYS[i].key) != 0)
			continue;
		if (current != NULL && strcmp(current, C_KEYS[i].a) == 0)
			return C_KEYS[i].b;
		return C_KEYS[i].a;
	}
	return NULL;
}

const char *ctl_mode_key_of(const char *mode)
{
	static const struct {
		const char *mode;
		const char *key;
	} C_OF[] = {
		{ "LSB", "SSB" }, { "USB", "SSB" }, { "CW", "CW" }, { "CW-R", "CW" }, { "RTTY", "RTTY" },
		{ "RTTY-R", "RTTY" }, { "PSK", "PSK" }, { "PSK-R", "PSK" }, { "AM", "AM" }, { "FM", "FM" },
		{ "DV", "DV" },
	};

	for (size_t i = 0; mode != NULL && i < sizeof(C_OF) / sizeof(C_OF[0]); i++) {
		if (strcmp(mode, C_OF[i].mode) == 0)
			return C_OF[i].key;
	}
	return NULL;
}

int ctl_mode_num(const struct rig_def *def, const char *name)
{
	if (def == NULL || name == NULL)
		return -1;
	for (size_t i = 0; i < def->n_modes; i++) {
		if (strcmp(def->modes[i].name, name) == 0)
			return def->modes[i].num;
	}
	return -1;
}

int ctl_next_filter(int filter)
{
	return filter >= 1 && filter < 3 ? filter + 1 : 1;
}

uint64_t ctl_band_default(const char *key)
{
	static const struct {
		const char *key;
		uint64_t hz;
	} C_BANDS[] = {
		{ "1.8", 1840000 }, { "3.5", 3573000 }, { "5", 5357000 }, { "7", 7074000 }, { "10", 10136000 },
		{ "14", 14074000 }, { "18", 18100000 }, { "21", 21074000 }, { "24", 24915000 },
		{ "28", 28074000 }, { "50", 50313000 }, { "70", 70154000 }, { "AIR", 124000000 }, { "144", 144174000 },
		{ "430", 432174000 }, { "1200", 1296174000 }, { "GENE", 9600000 },
	};

	for (size_t i = 0; i < sizeof(C_BANDS) / sizeof(C_BANDS[0]); i++) {
		if (strcmp(C_BANDS[i].key, key) == 0)
			return C_BANDS[i].hz;
	}
	return 0;
}

size_t ctl_band_keys(const struct rig_def *def, const char **keys, size_t max)
{
	static const struct {
		const char *key;
		const char *band;	/* the rig file's band name */
	} C_KEYS[] = {
		{ "1.8", "160m" }, { "3.5", "80m" }, { "5", "60m" }, { "7", "40m" }, { "10", "30m" }, { "14", "20m" },
		{ "18", "17m" }, { "21", "15m" }, { "24", "12m" }, { "28", "10m" }, { "50", "6m" },
		{ "70", "4m" }, { "AIR", "Air" }, { "144", "2m" }, { "430", "70cm" }, { "1200", "23cm" },
	};
	size_t n = 0;

	for (size_t i = 0; i < sizeof(C_KEYS) / sizeof(C_KEYS[0]) && n < max; i++) {
		bool have = def == NULL && i < 11;	/* no rig yet: the HF keys (60 m included) */

		for (size_t b = 0; def != NULL && b < def->n_bands && b < RIG_MAX_BANDS; b++) {
			if (strcmp(def->bands[b].name, C_KEYS[i].band) == 0)
				have = true;
		}
		if (have)
			keys[n++] = C_KEYS[i].key;
	}
	return n;
}

const char *ctl_mode_name(const struct rig_def *def, int reg)
{
	if (def == NULL)
		return "";
	for (size_t i = 0; i < def->n_modes; i++) {
		if (def->modes[i].reg == reg)
			return def->modes[i].name;
	}
	return "";
}
