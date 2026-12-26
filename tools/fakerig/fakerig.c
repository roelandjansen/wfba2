// SPDX-License-Identifier: GPL-3.0-or-later
//
// fakerig: a fake Icom LAN radio. See fakerig.h.
//
// Protocol side as the libx6100_app core expects it (core/control.c, civ_stream.c,
// audio_stream.c, udp_stream.c): are-you-there / I-am-here / ready on each stream,
// login, token confirm / renew / remove, one radio in the capabilities list,
// connection info "available", stream request answered with the CI-V and audio
// ports, pings both ways (stamped with the time of day in ms), disconnect.
//

#include "fakerig.h"

#include <arpa/inet.h>
#include <errno.h>
#include <math.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include "core/passcode.h"
#include "core/proto.h"
#include "core/rigfile.h"

#define C_SRV_ID		0x46524947u	/* "FRIG" */
#define C_CONTROLLER		0xe0
#define C_MAX_VALUES		512
#define C_VALUE_MAX		32	/* a Send CW frame: 30 characters */
#define C_MEMORIES		101
#define C_EDGE_RANGES		16
#define C_BSR_CODES		100	/* band stacking register codes 1-99 */
#define C_SCOPE_CHUNK		50		/* data bytes per Scope Wave Data frame, as Icom */
#define C_AUDIO_PERIOD_MS	20
#define C_AUDIO_MAX_PAYLOAD	1000
#define C_PING_MS		500
#define C_METER_MS		100
#define C_COMMONCAP		0x8010
#define C_PI			3.14159265358979323846

enum stream_id {
	ST_CONTROL,
	ST_CIV,
	ST_AUDIO
};

//
// CI-V command kinds the fake models; everything else is a stored value
//

enum kind {
	K_GENERIC,
	K_IGNORE,
	K_ID,
	K_FREQ_GET,
	K_FREQ_SET,
	K_MODE_GET,
	K_MODE_SET,
	K_FREQ_RX,
	K_FREQ_UNSEL,		/* IC-9700 / 705: Unselected Freq / Mode (25 01 / 26 01): the VFO not selected */
	K_MODE_UNSEL,
	K_MODE_RX,
	K_DATA_FILTER,
	K_RXBYTE,		/* scope settings: the first data byte is the receiver */
	K_SWAP,
	K_EQUAL,
	K_DW_OFF,
	K_DW_ON,
	K_DW,
	K_MAIN_SELECT,
	K_SUB_SELECT,
	K_SEL_BAND,
	K_SCOPE_RX,
	K_SCOPE_DUAL,
	K_SCOPE_ON,
	K_SCOPE_OUTPUT,
	K_S_METER,
	K_TX_METER,
	K_VD_METER,
	K_ID_METER,
	K_TRANSMIT,
	K_MEM,			/* Memory Contents: read (the channel) or write a channel */
	K_MEM_MODE,		/* Memory Mode: select a channel */
	K_MEM_WRITE,
	K_VFO_MODE,		/* VFO Mode (07): out of memory mode (2026-12-12) */
	K_MEM_TO_VFO,
	K_MEM_CLEAR,
	K_FIXED_EDGE,		/* Scope Fixed Edge Freq: range, edge, low, high */
	K_BSR			/* Band Stacking Reg: band, register; what the band last held */
};

struct stream {
	int fd;
	uint16_t port;
	struct sockaddr_in peer;
	bool have_peer;
	uint16_t seq;		/* tracked packets */
	uint16_t ping_seq;
	uint16_t send_seq_b;	/* CI-V / audio inner sequence (big endian on the wire) */
	uint32_t client_id;
	int64_t t_ping;
};

struct value {
	int cmd;
	int rx;			/* -1: one value for the rig */
	uint8_t len;
	uint8_t d[C_VALUE_MAX];
};

struct mem {
	bool used;
	uint64_t freq;
	uint8_t mode;
	uint8_t filter;
	uint8_t data;
	char name[11];
	uint8_t raw[128];	/* 2026-12-22: the record a client wrote after the channel, given back as is */
	size_t raw_n;		/* 0: none (MW, clear): the IC-7610 layout is made up */
};

struct rx_state {
	uint64_t freq;
	uint8_t mode;		/* mode register */
	uint8_t data;
	uint8_t filter;
	int s_meter;		/* 0-241, wanders */
	int64_t t_scope;
	bool have_bins;
	uint8_t bins[1024];	/* the last row: sent again while HOLD is on */
};

struct fakerig {
	pthread_mutex_t lock;
	struct fakerig_opts o;
	struct rig_def def;
	enum kind kind[RIG_MAX_CMDS];
	struct stream st[FAKERIG_STREAMS];
	struct fakerig_stats stats;

	//
	// Rig state
	//
	struct rx_state rx[2];
	int selected;
	bool dual_watch;
	bool transmit;
	int scope_rx;
	bool scope_dual;
	bool scope_on;
	bool scope_output;

	//
	// Memory channels, by channel (1-based as the IC-7610 / 785x / 7760), the selected one
	//
	struct mem mem[C_MEMORIES + 1];
	int mem_sel;
	bool mem_mode;		/* in memory mode: a channel selected (08), not back in VFO mode (07) */

	//
	// Scope fixed edges, by range - 1 and edge - 1 (the rig file's edge ranges)
	//
	struct { uint64_t low; uint64_t high; } edge[C_EDGE_RANGES][4];

	//
	// Band stacking registers, by the rig file's BSR code: the selected receiver's
	// frequency, mode, data and filter when it last left the band (the latest register)
	//
	struct { bool valid; uint64_t freq; uint8_t mode; uint8_t data; uint8_t filter; } bsr[C_BSR_CODES];
	size_t n_values;
	struct value values[C_MAX_VALUES];

	//
	// Client session
	//
	bool client;
	uint32_t token;
	uint8_t rx_codec;
	uint8_t tx_codec;
	uint32_t tx_rate;	/* the TX audio's rate (connection info, 2026-12-24) */
	FILE *txrec;		/* console txrec FILE: the TX audio (16-bit mono PCM) recorded as a WAV */
	bool scope_tx_zero;	/* console scopetx zero: all-zero scope rows while transmitting (IC-7110) */
	uint32_t txrec_bytes;
	uint32_t rx_rate;
	bool audio_ok;
	uint64_t audio_pos;	/* samples sent */
	int64_t t_audio;
	int64_t t_meter;
	uint32_t rand_state;
	int unknown_logged;
	int scope_gap_pct;	/* scope rows: the last part zero (the X6100 at its widest span) */

	//
	// IC-9700 firmware rules (refusals, framing; a CI-V study of firmware E1.50), and the
	// test hook's capture of the CI-V answers in place of the network
	//
	bool ic9700;
	int gateway;		/* DV gateway: 0 off, 1 terminal mode, 2 access point mode */
	char dvrx_call[37];	/* DV received (20 00): caller 8, note 4, UR, R1, R2 (8 each); "" none heard */
	char dvrx_msg[21];	/* 20 01 */
	bool dvrx_busy;		/* 20 02 bit 0: receiving */

	//
	// A WAV played as a receiver's audio (2026-12-24, console wav main|sub FILE: RADE modem
	// audio for wfba2's FreeDV receiver): 16-bit mono at its own rate, once
	//
	int16_t *wav;
	size_t wav_n;
	uint32_t wav_rate;
	int wav_rx;		/* 0 MAIN, 1 SUB, -1 none */
	uint64_t wav_from;	/* audio_pos when it started */
	uint8_t *cap;
	size_t cap_max;
	size_t cap_n;
};

//
// Time, logging, small helpers
//

static int64_t now_ms(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static uint32_t day_ms(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_REALTIME, &ts);
	return (uint32_t)((ts.tv_sec % 86400) * 1000 + ts.tv_nsec / 1000000);
}

static void say(const struct fakerig *f, const char *fmt, ...) __attribute__((format(printf, 2, 3)));

static void say(const struct fakerig *f, const char *fmt, ...)
{
	va_list ap;

	if (!f->o.verbose)
		return;
	va_start(ap, fmt);
	fprintf(stderr, "fakerig: ");
	vfprintf(stderr, fmt, ap);
	fprintf(stderr, "\n");
	va_end(ap);
}

static uint32_t rnd(struct fakerig *f)
{
	f->rand_state = f->rand_state * 1103515245u + 12345u;
	return (f->rand_state >> 8) & 0xffffu;
}

static uint8_t bcd1(int v)
{
	return (uint8_t)(((v / 10) % 10) << 4 | (v % 10));
}

static int unbcd1(uint8_t b)
{
	return (b >> 4) * 10 + (b & 0x0f);
}

// 0-255 as Icom levels: two BCD bytes, 0x01 0x28 = 128
static void bcd2(int v, uint8_t out[2])
{
	out[0] = bcd1(v / 100);
	out[1] = bcd1(v % 100);
}

static int unbcd2(const uint8_t *d)
{
	return unbcd1(d[0]) * 100 + unbcd1(d[1]);
}

static void freq_bcd(uint64_t hz, uint8_t out[5])
{
	for (int i = 0; i < 5; i++) {
		out[i] = (uint8_t)((hz % 10) | ((hz / 10) % 10) << 4);
		hz /= 100;
	}
}

static uint64_t bcd_freq(const uint8_t *d, size_t n)
{
	uint64_t hz = 0;
	uint64_t m = 1;

	for (size_t i = 0; i < n; i++) {
		hz += (uint64_t)(d[i] & 0x0f) * m;
		m *= 10;
		hz += (uint64_t)(d[i] >> 4) * m;
		m *= 10;
	}
	return hz;
}

//
// Sockets and packets
//

static int open_socket(struct stream *s, const char *addr, uint16_t port)
{
	struct sockaddr_in sa;
	socklen_t sl = sizeof(sa);

	memset(&sa, 0, sizeof(sa));
	sa.sin_family = AF_INET;
	sa.sin_port = htons(port);
	if (inet_pton(AF_INET, addr, &sa.sin_addr) != 1)
		return -1;
	s->fd = socket(AF_INET, SOCK_DGRAM, 0);
	if (s->fd < 0)
		return -1;
	if (bind(s->fd, (struct sockaddr *)(void *)&sa, sizeof(sa)) != 0) {
		close(s->fd);
		s->fd = -1;
		return -1;
	}
	getsockname(s->fd, (struct sockaddr *)(void *)&sa, &sl);
	s->port = ntohs(sa.sin_port);
	return 0;
}

static void hdr(struct fakerig *f, int sid, uint8_t *p, size_t len, uint16_t type)
{
	memset(p, 0, len);
	proto_put_le32(p + PROTO_OFF_LEN, (uint32_t)len);
	proto_put_le16(p + PROTO_OFF_TYPE, type);
	proto_put_le32(p + PROTO_OFF_SENTID, C_SRV_ID + (uint32_t)sid);
	proto_put_le32(p + PROTO_OFF_RCVDID, f->st[sid].client_id);
}

static void send_raw(struct fakerig *f, int sid, uint8_t *p, size_t len, bool tracked)
{
	struct stream *s = &f->st[sid];

	if (!s->have_peer)
		return;
	if (tracked) {
		s->seq++;
		proto_put_le16(p + PROTO_OFF_SEQ, s->seq);
	}
	sendto(s->fd, p, len, 0, (struct sockaddr *)(void *)&s->peer, sizeof(s->peer));
}

//
// Rig file: kinds and defaults
//

static enum kind kind_of(const char *type)
{
	static const struct {
		const char *type;
		enum kind kind;
	} C_KINDS[] = {
		{ "Freq (TRX)", K_IGNORE }, { "Mode (TRX)", K_IGNORE }, { "Scope Wave Data", K_IGNORE },
		{ "Transceiver ID", K_ID },
		{ "Freq Get", K_FREQ_GET }, { "Selected Freq", K_FREQ_GET }, { "Unselected Freq", K_FREQ_UNSEL },
		{ "Freq Set", K_FREQ_SET },
		{ "Mode Get", K_MODE_GET }, { "Selected Mode", K_MODE_GET }, { "Unselected Mode", K_MODE_UNSEL },
		{ "Mode Set", K_MODE_SET },
		{ "RX Frequency", K_FREQ_RX }, { "RX Mode", K_MODE_RX },
		{ "Data Mode Filter", K_DATA_FILTER },
		{ "Scope Mode", K_RXBYTE }, { "Scope Span", K_RXBYTE }, { "Scope Edge", K_RXBYTE },
		{ "Scope Hold", K_RXBYTE }, { "Scope Ref", K_RXBYTE }, { "Scope Speed", K_RXBYTE },
		{ "Scope VBW", K_RXBYTE }, { "Scope RBW", K_RXBYTE }, { "Scope Center Type", K_RXBYTE },
		{ "VFO Swap M/S", K_SWAP }, { "VFO Equal MS", K_EQUAL },
		{ "Memory Contents", K_MEM }, { "Memory Mode", K_MEM_MODE }, { "Memory Write", K_MEM_WRITE },
		{ "VFO Mode", K_VFO_MODE }, { "VFO Mode Select", K_VFO_MODE },
		{ "Memory to VFO", K_MEM_TO_VFO }, { "Memory Clear", K_MEM_CLEAR },
		{ "Scope Fixed Edge Freq", K_FIXED_EDGE },
		{ "Band Stacking Reg", K_BSR },
		{ "VFO Dual Watch Off", K_DW_OFF }, { "VFO Dual Watch On", K_DW_ON }, { "VFO Dual Watch", K_DW },
		{ "VFO Main Select", K_MAIN_SELECT }, { "VFO Sub Select", K_SUB_SELECT },
		{ "VFO Main/Sub Band", K_SEL_BAND },
		{ "Scope Main/Sub", K_SCOPE_RX }, { "Scope Single/Dual", K_SCOPE_DUAL },
		{ "Scope On/Off", K_SCOPE_ON }, { "Scope Data Output", K_SCOPE_OUTPUT },
		{ "S Meter", K_S_METER },
		{ "Power Meter", K_TX_METER }, { "SWR Meter", K_TX_METER }, { "ALC Meter", K_TX_METER },
		{ "Comp Meter", K_TX_METER }, { "Vd Meter", K_VD_METER }, { "Id Meter", K_ID_METER },
		{ "Transceiver Status", K_TRANSMIT },
	};

	for (size_t i = 0; i < sizeof(C_KINDS) / sizeof(C_KINDS[0]); i++) {
		if (strcmp(C_KINDS[i].type, type) == 0)
			return C_KINDS[i].kind;
	}
	return K_GENERIC;
}

// A rig whose bands are in groups (an IC-9700: core addition 45)
static bool group_rig(const struct fakerig *f)
{
	for (size_t i = 0; i < f->def.n_bands; i++) {
		if (f->def.bands[i].group != 0)
			return true;
	}
	return false;
}

// A frequency set to receiver rx the rig refuses: with dual watch on, into the band group
// the other receiver is on (the IC-9700 answers FA, no swap: a trace)
static bool group_taken(const struct fakerig *f, int rx, uint64_t hz)
{
	const int g = rigfile_band_group(&f->def, hz);

	return g != 0 && f->dual_watch && g == rigfile_band_group(&f->def, f->rx[1 - rx].freq);
}

// The duplex offset of a band: 600 kHz on 2 m, 1.6 MHz on 70 cm, 20 MHz on 23 cm (the
// rig keeps one per band); 1.6 MHz elsewhere
static uint64_t band_offset(const struct fakerig *f, uint64_t hz)
{
	switch (rigfile_band_group(&f->def, hz)) {
	case 1:
		return 600000u;
	case 3:
		return 20000000u;
	default:
		return 1600000u;
	}
}

// The value a get returns before anything was set (as a rig fresh from reset)
static size_t default_value(const struct fakerig *f, const char *type, const uint8_t *cmd, size_t n, uint8_t *out)
{
	static const struct {
		const char *type;
		int level;		/* -1: one byte below */
		uint8_t byte;
	} C_DEFAULTS[] = {
		{ "AF Gain", 100, 0 }, { "RF Gain", 255, 0 }, { "Squelch", 0, 0 }, { "RF Power", 128, 0 },
		{ "Mic Gain", 128, 0 }, { "NR Level", 128, 0 }, { "NB Level", 128, 0 }, { "PBT Inner", 128, 0 },
		{ "PBT Outer", 128, 0 }, { "CW Pitch", 128, 0 }, { "Key Speed", 128, 0 },
		{ "Monitor Gain", 128, 0 }, { "Compressor Level", 64, 0 }, { "Notch Filter", 128, 0 },
		{ "APF Type Level", 128, 0 }, { "DIGI-SEL Shift", 128, 0 },
		{ "AGC Status", -1, 0x02 }, { "Tuning Step", -1, 0x03 }, { "Filter Width", -1, 0x28 },
		{ "Split/Duplex", -1, 0x00 },
	};

	(void)f;
	for (size_t i = 0; i < sizeof(C_DEFAULTS) / sizeof(C_DEFAULTS[0]); i++) {
		if (strcmp(C_DEFAULTS[i].type, type) != 0)
			continue;
		if (C_DEFAULTS[i].level < 0) {
			out[0] = C_DEFAULTS[i].byte;
			return 1;
		}
		bcd2(C_DEFAULTS[i].level, out);
		return 2;
	}

	//
	// Several bytes: the antenna and its RX-ANT (IC-7610 / 785x), RIT 0 Hz with its sign
	//
	if (strcmp(type, "Antenna") == 0) {
		out[0] = 0x00;
		out[1] = 0x00;
		return 2;
	}
	if (strcmp(type, "RIT Frequency") == 0) {
		out[0] = 0x00;
		out[1] = 0x00;
		out[2] = 0x00;
		return 3;
	}
	if (strcmp(type, "Read Freq Offset") == 0) {
		// The duplex offset (0C), the selected band's: BCD from the 100 Hz digit
		const uint64_t u = band_offset(f, f->rx[f->selected].freq) / 100u;

		out[0] = (uint8_t)((u % 10u) | ((u / 10u % 10u) << 4));
		out[1] = (uint8_t)((u / 100u % 10u) | ((u / 1000u % 10u) << 4));
		out[2] = (uint8_t)((u / 10000u % 10u) | ((u / 100000u % 10u) << 4));
		return 3;
	}
	{
		// D-STAR (libx6100_app additions 63, 64): a station on a local repeater, as the
		// IC-9700 trace answered (MY 8 + note 4, UR / R1 / R2 3 x 8, the message 20)
		static const struct { const char *type; const char *text; } C_DV[] = {
			{ "DV MY Call", "PA0FAK  RIG " },
			{ "DV TX Call", "CQCQCQ  PI1FAK B        " },
			{ "DV TX Message", "fakerig D-STAR      " },
		};

		for (size_t i = 0; i < sizeof(C_DV) / sizeof(C_DV[0]); i++) {
			if (strcmp(type, C_DV[i].type) == 0) {
				memcpy(out, C_DV[i].text, strlen(C_DV[i].text));
				return strlen(C_DV[i].text);
			}
		}
	}
	if (strcmp(type, "DTCS Code/Polarity") == 0) {
		// 023, TX and RX normal
		out[0] = 0x00;
		out[1] = 0x00;
		out[2] = 0x23;
		return 3;
	}
	if (strcmp(type, "Tone Frequency") == 0 || strcmp(type, "TSQL Frequency") == 0) {
		// 88.5 Hz, the IC-7610's default tones
		out[0] = 0x00;
		out[1] = 0x08;
		out[2] = 0x85;
		return 3;
	}

	//
	// Unknown: levels (14 xx) and meters (15 xx) are two bytes, the rest one
	//
	if (n >= 1 && (cmd[0] == 0x14 || cmd[0] == 0x15)) {
		out[0] = 0;
		out[1] = 0;
		return 2;
	}
	out[0] = 0;
	return 1;
}

// A memory channel the rig file has (MemStart .. MemStart + Memories - 1; 2026-12-22: 1 ..
// C_MEMORIES was taken for every rig, and the IC-705 / 7110 channel 0 was refused)
static bool mem_ch_ok(const struct fakerig *f, int ch)
{
	const int n = f->def.memories > 0 ? f->def.memories : C_MEMORIES;

	return ch >= f->def.mem_start && ch < f->def.mem_start + n && ch >= 0 && ch <= C_MEMORIES;
}

// The memory group bytes before the channel in 1A 00 (MemFormat %1.2a: IC-705 / 7110 two,
// %1.1a: IC-9700 one; none on the IC-7610 / 785x / 7760)
static size_t mem_group_len(const struct fakerig *f)
{
	for (size_t i = 0; i < f->def.n_memfmt; i++)
		if (f->def.memfmt[i].spec == 'a' && f->def.memfmt[i].pos == 1)
			return (size_t)f->def.memfmt[i].len;
	return 0;
}

static struct value *value_find(struct fakerig *f, int cmd, int rx)
{
	for (size_t i = 0; i < f->n_values; i++) {
		if (f->values[i].cmd == cmd && f->values[i].rx == rx)
			return &f->values[i];
	}
	return NULL;
}

static void value_store(struct fakerig *f, int cmd, int rx, const uint8_t *d, size_t len)
{
	struct value *v = value_find(f, cmd, rx);

	if (v == NULL) {
		if (f->n_values >= C_MAX_VALUES)
			return;
		v = &f->values[f->n_values++];
		v->cmd = cmd;
		v->rx = rx;
	}
	if (len > C_VALUE_MAX)
		len = C_VALUE_MAX;
	v->len = (uint8_t)len;
	memcpy(v->d, d, len);
}

// The frequency a band reports: while transmitting with duplex the TX frequency, the
// receive one plus / minus the band's offset, as an IC-9700 does
static uint64_t reported_freq(struct fakerig *f, int band)
{
	const uint64_t hz = f->rx[band].freq;
	int cmd = -1;
	const struct value *v;

	if (!f->transmit || band != f->selected)
		return hz;
	for (size_t i = 0; i < f->def.n_cmds; i++) {
		if (strcmp(f->def.cmds[i].type, "Split/Duplex") == 0) {
			cmd = (int)i;
			break;
		}
	}
	v = cmd >= 0 ? value_find(f, cmd, -1) : NULL;
	if (v == NULL || v->len < 1)
		return hz;
	if (v->d[0] == 0x12)
		return hz + band_offset(f, hz);
	if (v->d[0] == 0x11 && hz > band_offset(f, hz))
		return hz - band_offset(f, hz);
	return hz;
}

static int cmd_index(const struct fakerig *f, const char *type)
{
	for (size_t i = 0; i < f->def.n_cmds; i++) {
		if (strcmp(f->def.cmds[i].type, type) == 0)
			return (int)i;
	}
	return -1;
}

// A stored value of a receiver-byte scope setting (receiver 0 / 1), else its default
static size_t scope_setting(struct fakerig *f, const char *type, int rx, uint8_t *out)
{
	const int cmd = cmd_index(f, type);
	const struct value *v = cmd >= 0 ? value_find(f, cmd, rx) : NULL;

	if (v != NULL) {
		memcpy(out, v->d, v->len);
		return v->len;
	}
	if (strcmp(type, "Scope Span") == 0) {
		// +-25 kHz if the rig has it, else its first span
		uint32_t hz = f->def.n_spans > 0 ? f->def.spans[0].freq : 25000;

		for (size_t i = 0; i < f->def.n_spans; i++) {
			if (f->def.spans[i].freq == 25000)
				hz = 25000;
		}
		freq_bcd(hz, out);
		return 5;
	}
	if (strcmp(type, "Scope Ref") == 0) {
		out[0] = 0;
		out[1] = 0;
		out[2] = 0;
		return 3;
	}
	out[0] = (strcmp(type, "Scope Edge") == 0 || strcmp(type, "Scope Speed") == 0) ? 0x01 : 0x00;
	return 1;
}

// Scope Ref as tenths of a dB: 12 50 01 = -12.5 dB (10 / 1 dB, 0.1 / 0.01 dB, sign)
static int scope_ref_tenths(struct fakerig *f, int rx)
{
	uint8_t d[C_VALUE_MAX];
	int tenths;

	if (scope_setting(f, "Scope Ref", rx, d) < 3)
		return 0;
	tenths = unbcd1(d[0]) * 10 + unbcd1(d[1]) / 10;
	return d[2] != 0 ? -tenths : tenths;
}

static int scope_byte(struct fakerig *f, const char *type, int rx)
{
	uint8_t d[C_VALUE_MAX];

	scope_setting(f, type, rx, d);
	return d[0];
}


//
// CI-V out
//

static void civ_send(struct fakerig *f, const uint8_t *frame, size_t len)
{
	uint8_t p[0x15 + 1024];

	// The test hook: the answers into its buffer, not onto the network
	if (f->cap != NULL) {
		if (f->cap_n + len <= f->cap_max) {
			memcpy(f->cap + f->cap_n, frame, len);
			f->cap_n += len;
		}
		return;
	}
	if (!f->stats.civ_open || len > 1024)
		return;
	hdr(f, ST_CIV, p, 0x15 + len, 0);
	p[0x10] = 0xc1;
	proto_put_le16(p + 0x11, (uint16_t)len);
	proto_put_be16(p + 0x13, ++f->st[ST_CIV].send_seq_b);
	memcpy(p + 0x15, frame, len);
	send_raw(f, ST_CIV, p, 0x15 + len, true);
}

// FE FE to civ [29 rx] cmd... data... FD. (An IC-9700 sends a data byte of FA or above as
// FF and its low nibble, in D-STAR data (22) and 1A E6 only: neither is modelled here)
static void civ_reply(struct fakerig *f, uint8_t to, int prefix_rx, const uint8_t *cmd, size_t n,
		const uint8_t *d, size_t dl)
{
	uint8_t fr[160];
	size_t k = 0;

	if (n + dl + 8 > sizeof(fr))
		return;
	fr[k++] = 0xfe;
	fr[k++] = 0xfe;
	fr[k++] = to;
	fr[k++] = (uint8_t)f->def.civ_address;
	if (prefix_rx >= 0) {
		fr[k++] = 0x29;
		fr[k++] = (uint8_t)prefix_rx;
	}
	memcpy(fr + k, cmd, n);
	k += n;
	if (dl > 0)
		memcpy(fr + k, d, dl);
	k += dl;
	fr[k++] = 0xfd;
	civ_send(f, fr, k);
}

static void civ_ack(struct fakerig *f, uint8_t to, bool ok)
{
	const uint8_t c = ok ? 0xfb : 0xfa;

	civ_reply(f, to, -1, &c, 1, NULL, 0);
}

// The selected receiver's frequency as CI-V transceive (the rig's own knob)
static void civ_transceive_freq(struct fakerig *f)
{
	const uint8_t cmd = 0x00;
	uint8_t d[5];

	if (f->stats.standby)
		return;
	freq_bcd(f->rx[f->selected].freq, d);
	civ_reply(f, 0x00, -1, &cmd, 1, d, 5);
}

static void civ_transceive_mode(struct fakerig *f)
{
	const uint8_t cmd = 0x01;
	const uint8_t d[2] = { bcd1(f->rx[f->selected].mode), f->rx[f->selected].filter };

	if (f->stats.standby)
		return;
	civ_reply(f, 0x00, -1, &cmd, 1, d, 2);
}

//
// CI-V in: one command (after FE FE to from, FD removed)
//

static int meter_value(struct fakerig *f, enum kind k, const char *type, int rx)
{
	if (k == K_S_METER)
		return f->transmit && rx == f->selected ? 0 : f->rx[rx].s_meter;
	if (k == K_VD_METER)
		return 210;
	if (k == K_ID_METER)
		return f->transmit ? 140 : 12;
	if (!f->transmit)
		return 0;
	if (strcmp(type, "Power Meter") == 0)
		return 120 + (int)(rnd(f) % 8);
	if (strcmp(type, "SWR Meter") == 0)
		return 20;
	if (strcmp(type, "ALC Meter") == 0)
		return 60 + (int)(rnd(f) % 30);
	return 40 + (int)(rnd(f) % 40);	/* Comp */
}

// The band a frequency / mode read or set acts on: 25 / 26 (Selected Freq / Mode) are
// the MAIN band's whichever band is selected (a real IC-9700, 2026-11-29); 03 / 04 and
// the rest the selected one's
static int band_of(const struct fakerig *f, const struct rig_cmd *c)
{
	return c->n >= 1 && (c->bytes[0] == 0x25 || c->bytes[0] == 0x26) ? 0 : f->selected;
}

// The band stacking register code of the rig file band a frequency is in, 0 none
static int bsr_of(const struct fakerig *f, uint64_t hz)
{
	for (size_t i = 0; i < f->def.n_bands; i++) {
		if (hz >= f->def.bands[i].start && hz <= f->def.bands[i].end)
			return f->def.bands[i].bsr > 0 && f->def.bands[i].bsr < C_BSR_CODES ? f->def.bands[i].bsr : 0;
	}
	return 0;
}

// After a command: when the selected receiver left its band, that band's latest register
// takes what it held there (as the rig does; another receiver selected is no band change)
// A band stacking register code some band of the rig file has
static bool bsr_known(const struct fakerig *f, int code)
{
	for (size_t i = 0; i < f->def.n_bands && i < RIG_MAX_BANDS; i++) {
		if (f->def.bands[i].bsr == code)
			return true;
	}
	return false;
}

static void bsr_follow(struct fakerig *f, const struct rx_state *was, int was_selected)
{
	const int from = bsr_of(f, was->freq);

	if (from == 0 || was_selected != f->selected || from == bsr_of(f, f->rx[f->selected].freq))
		return;
	f->bsr[from].valid = true;
	f->bsr[from].freq = was->freq;
	f->bsr[from].mode = was->mode;
	f->bsr[from].data = was->data;
	f->bsr[from].filter = was->filter;
}


//
// IC-9700 firmware rules (a CI-V study of firmware E1.50: radio, emulator and the firmware
// read), ahead of the rig file: true when the command was answered (or dropped) here
//

static bool sat_on(struct fakerig *f)
{
	const struct value *v = value_find(f, cmd_index(f, "Satellite Mode"), -1);

	return v != NULL && v->len >= 1 && v->d[0] != 0;
}

static bool ic9700_rules(struct fakerig *f, uint8_t from, const uint8_t *p, size_t len)
{
	const uint8_t c = p[0];
	const uint8_t z = 0x00;

	// No table entry: commands F0 and up are ignored (no reply), 00 and 01 (the rig's own
	// broadcasts) never answered, above 28 and 12 / 1D refused
	if (c >= 0xf0 || c == 0x00 || c == 0x01)
		return true;
	if (c > 0x28 || c == 0x12 || c == 0x1d) {
		civ_ack(f, from, false);
		return true;
	}

	// DV gateway (firmware E1.50): access point mode refuses every command; terminal mode
	// 02, 03, 14 0A (RF power), 14 0D, 14 12, the noise blanker (16 22), ANF (16 41), AFC
	// (16 4A, the IC-9700.rig's AFC Function) and the scope's 27 1x, among others
	if (f->gateway == 2) {
		civ_ack(f, from, false);
		return true;
	}
	if (f->gateway == 1 && (c == 0x02 || c == 0x03 ||
			(c == 0x14 && len >= 2 && (p[1] == 0x0a || p[1] == 0x0d || p[1] == 0x12)) ||
			(c == 0x16 && len >= 2 && (p[1] == 0x22 || p[1] == 0x41 || p[1] == 0x4a)) ||
			(c == 0x27 && len >= 2 && p[1] >= 0x10 && p[1] <= 0x1f))) {
		civ_ack(f, from, false);
		return true;
	}

	// 20 00 / 01 / 02 with 02 (libx6100_app addition 69): what is received in DV, answered
	// with the 02 echoed, two flag bytes before the call signs and the status 50 / 00, as the
	// IC-9700 answers (trace 2026-12-11);
	// refused outside DV
	if (c == 0x20 && len >= 2 && p[1] <= 0x02) {
		uint8_t d[40];
		size_t n = 0;

		if (len != 3 || p[2] != 0x02 || f->rx[f->selected].mode != 17) {	/* DV: register 17 (BCD on the wire) */
			civ_ack(f, from, false);
			return true;
		}
		if (p[1] == 0x00) {
			d[0] = 0x00;	/* two flag bytes, as the IC-9700 (trace 2026-12-11) */
			d[1] = 0x00;
			memset(d + 2, ' ', 36);
			memcpy(d + 2, f->dvrx_call, strlen(f->dvrx_call));
			n = 38;
		} else if (p[1] == 0x01) {
			memset(d, ' ', 20);
			memcpy(d, f->dvrx_msg, strlen(f->dvrx_msg));
			n = 20;
		} else {
			d[0] = f->dvrx_busy ? 0x50 : 0x00;	/* IC-9700: 50 receiving, 00 idle */
			n = 1;
		}
		civ_reply(f, from, -1, p, 3, d, n);
		return true;
	}

	// 20 03 02 / 20 04 02 (libx6100_app addition 70): the D-PRS position and GPS message of
	// the station heard, laid out as Icom's CI-V reference has them (a station in Utrecht,
	// JO22NC); FF when nothing heard; refused outside DV. 20 03 02 00 refused too, as the IC-9700
	// does (FA, 2026-12-16; the data number 00 was asked with till then)
	if (c == 0x20 && len >= 2 && (p[1] == 0x03 || p[1] == 0x04)) {
		static const uint8_t C_POS[] = {
			0x52, 0x05, 0x12, 0x30, 0x01, 0x00, 0x05, 0x07, 0x45, 0x60, 0x01,
			0x00, 0x01, 0x23, 0x00, 0x00, 0x90, 0x00, 0x01, 0x05,
			0x20, 0x26, 0x12, 0x11, 0x21, 0x59, 0x51, 0x05, 0x02, 0x03, 0x00 };
		const bool heard = f->dvrx_call[0] != '\0';
		uint8_t d[64];
		size_t n = 0;
		char call[10];

		if (len != 3 || p[2] != 0x02 ||
				f->rx[f->selected].mode != 17) {
			civ_ack(f, from, false);
			return true;
		}
		snprintf(call, sizeof(call), "%.*s-7", (int)strcspn(f->dvrx_call, " ") < 6 ? (int)strcspn(f->dvrx_call, " ") : 6,
			f->dvrx_call);
		if (!heard) {
			d[0] = 0xff;
			n = 1;
		} else if (p[1] == 0x03) {
			memset(d, ' ', 9);
			memcpy(d, call, strlen(call));
			d[9] = '/';
			d[10] = '>';
			memcpy(d + 11, C_POS, sizeof(C_POS));
			n = 11 + sizeof(C_POS);
		} else {
			memset(d, ' ', 9);
			memcpy(d, call, strlen(call));
			memcpy(d + 9, "fakerig mobile", 14);
			n = 23;
		}
		civ_reply(f, from, -1, p, 3, d, n);
		return true;
	}

	// 23 00 (GPS Position, libx6100_app addition 71): the rig's own position, a manual
	// position in Amsterdam (52 22.056N 004 54.246E, JO22KI), no altitude, course or speed
	if (c == 0x23 && len >= 2 && p[1] == 0x00) {
		static const uint8_t C_MY[] = {
			0x52, 0x22, 0x05, 0x60, 0x01, 0x00, 0x04, 0x54, 0x24, 0x60, 0x01,
			0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
			0x20, 0x26, 0x12, 0x11, 0x22, 0x00, 0x00 };

		if (len != 2) {
			civ_ack(f, from, false);
			return true;
		}
		civ_reply(f, from, -1, p, 2, C_MY, sizeof(C_MY));
		return true;
	}

	// 27 13 (single / dual scope on the IC-705 / 7610) is an empty placeholder: 00 only,
	// always reads 00
	if (c == 0x27 && len >= 2 && p[1] == 0x13) {
		if (len == 2)
			civ_reply(f, from, -1, p, 2, &z, 1);
		else
			civ_ack(f, from, len == 3 && p[2] == 0x00);
		return true;
	}

	// 1A 05 0129 (CI-V Link / Unlink): read only (unlinked, 00)
	if (c == 0x1a && len >= 4 && p[1] == 0x05 && p[2] == 0x01 && p[3] == 0x29) {
		if (len == 4)
			civ_reply(f, from, -1, p, 4, &z, 1);
		else
			civ_ack(f, from, false);
		return true;
	}

	// 1A 00 group channel: groups 01-03 (MemGroups), channels 0001-0107 (0100-0105 the
	// program scan edges, 0106-0107 the call channels); 1A 07 channel: the satellite
	// memories 0001-0099. Every channel here is blank: FF as its select byte
	if (c == 0x1a && len >= 4 && (p[1] == 0x00 || p[1] == 0x07)) {
		const bool sat = p[1] == 0x07;
		const size_t at = sat ? 2 : 3;
		const int group = sat ? 1 : unbcd1(p[2]);
		const int ch = len >= at + 2 ? unbcd2(p + at) : 0;
		const int groups = f->def.mem_groups > 0 ? f->def.mem_groups : 1;
		const int last = sat ? 99 : f->def.memories;	/* the rig file's SatMemories=99 is not read */
		const uint8_t blank = 0xff;

		if (group < 1 || group > groups || ch < 1 || ch > last) {
			civ_ack(f, from, false);
			return true;
		}
		if (len > at + 2)
			civ_ack(f, from, true);		/* a write: taken, kept blank here */
		else
			civ_reply(f, from, -1, p, at + 2, &blank, 1);
		return true;
	}

	// Satellite mode (16 5A 01): 25, 26, 07 01 and 0C refused, 0F reads 00; 16 5A itself
	// is refused while transmitting
	if (c == 0x16 && len >= 3 && p[1] == 0x5a && f->transmit) {
		civ_ack(f, from, false);
		return true;
	}
	if (sat_on(f)) {
		if (c == 0x25 || c == 0x26 || c == 0x0c || (c == 0x07 && len >= 2 && p[1] == 0x01)) {
			civ_ack(f, from, false);
			return true;
		}
		if (c == 0x0f && len == 1) {
			civ_reply(f, from, -1, p, 1, &z, 1);
			return true;
		}
	}
	return false;
}
static void handle_command(struct fakerig *f, uint8_t from, const uint8_t *p, size_t len)
{
	int prefix = -1;
	int cmd = -1;
	size_t used;
	const uint8_t *d;
	size_t dl;
	const struct rig_cmd *c;
	enum kind k;
	int rx;
	uint8_t out[160];	/* a value, a memory channel (IC-705 / 7110: 115), an IC-9700 band stacking register (47) */

	f->stats.civ_frames_in++;
	if (len == 0)
		return;
	if (f->o.trace) {
		char hex[3 * 32 + 1];
		size_t pos = 0;

		for (size_t i = 0; i < len && i < 32; i++)
			pos += (size_t)snprintf(hex + pos, sizeof(hex) - pos, "%02x ", p[i]);
		fprintf(stderr, "fakerig: civ in %s\n", hex);
	}

	// Power (18 00 / 18 01, Power Control): off acked, then silent as a rig in standby
	// (no CI-V answer, no audio, no scope) until switched on again
	if (p[0] == 0x18 && len >= 2 && (p[1] == 0x00 || p[1] == 0x01)) {
		const bool off = p[1] == 0x00;

		if (f->stats.standby && off)
			return;
		civ_ack(f, from, true);
		if (f->stats.standby != off)
			say(f, "power %s", off ? "off (standby)" : "on");
		f->stats.standby = off;
		return;
	}
	if (f->stats.standby)
		return;
	if (f->ic9700 && ic9700_rules(f, from, p, len))
		return;

	if (f->def.has_command29 && len >= 2 && p[0] == 0x29) {
		prefix = p[1] <= 1 ? p[1] : 0;
		p += 2;
		len -= 2;
	}

	for (used = len < 4 ? len : 4; used > 0 && cmd < 0; used--) {
		for (size_t i = 0; i < f->def.n_cmds; i++) {
			if (f->def.cmds[i].n == used && memcmp(f->def.cmds[i].bytes, p, used) == 0) {
				cmd = (int)i;
				break;
			}
		}
		if (cmd >= 0)
			break;
	}
	if (cmd < 0) {
		f->stats.civ_unknown++;
		if (f->unknown_logged++ < 10)
			say(f, "unknown CI-V command %02x%s", p[0], len > 1 ? " ..." : "");
		civ_ack(f, from, false);
		return;
	}

	c = &f->def.cmds[cmd];
	if (f->o.trace)
		fprintf(stderr, "fakerig:   = %s (kind %d)\n", c->type, (int)f->kind[cmd]);
	k = f->kind[cmd];
	d = p + c->n;
	dl = len - c->n;
	rx = prefix >= 0 ? prefix : f->selected;

	switch (k) {
	case K_IGNORE:
		return;

	case K_ID:
		out[0] = (uint8_t)f->def.civ_address;
		civ_reply(f, from, -1, c->bytes, c->n, out, 1);
		return;

	case K_FREQ_GET:
		// Selected Freq (25 00) with a frequency is a set
		if (dl >= 5) {
			if (group_taken(f, band_of(f, c), bcd_freq(d, 5))) {
				civ_ack(f, from, false);	/* the other receiver's band: FA */
				return;
			}
			f->rx[band_of(f, c)].freq = bcd_freq(d, 5);
			civ_ack(f, from, true);
			return;
		}
		freq_bcd(reported_freq(f, band_of(f, c)), out);
		civ_reply(f, from, -1, c->bytes, c->n, out, 5);
		return;

	case K_FREQ_SET:
		if (dl >= 5 && group_taken(f, f->selected, bcd_freq(d, 5))) {
			civ_ack(f, from, false);	/* the other receiver's band: FA */
			return;
		}
		if (dl >= 5)
			f->rx[f->selected].freq = bcd_freq(d, 5);
		civ_ack(f, from, dl >= 5);
		return;

	case K_MODE_GET:
		// Selected Mode (26 00) with a mode is a set: mode, data, filter
		if (dl >= 1) {
			f->rx[band_of(f, c)].mode = (uint8_t)unbcd1(d[0]);
			if (dl >= 3) {
				f->rx[band_of(f, c)].data = d[1];
				f->rx[band_of(f, c)].filter = d[2];
			} else if (dl == 2) {
				f->rx[band_of(f, c)].filter = d[1];
			}
			civ_ack(f, from, true);
			return;
		}
		out[0] = bcd1(f->rx[band_of(f, c)].mode);
		if (c->bytes[0] == 0x26) {	/* 26 00: the data mode too (2026-12-26); 04 has none */
			out[1] = f->rx[band_of(f, c)].data;
			out[2] = f->rx[band_of(f, c)].filter;
			civ_reply(f, from, -1, c->bytes, c->n, out, 3);
			return;
		}
		out[1] = f->rx[band_of(f, c)].filter;
		civ_reply(f, from, -1, c->bytes, c->n, out, 2);
		return;

	case K_MODE_SET:
		if (dl >= 1) {
			f->rx[f->selected].mode = (uint8_t)unbcd1(d[0]);
			if (dl >= 2)
				f->rx[f->selected].filter = d[1];
		}
		civ_ack(f, from, dl >= 1);
		return;

	case K_FREQ_RX:
	case K_MODE_RX: {
		// 25 / 26: 00 MAIN, 01 SUB, whichever is selected (as a real IC-7851 and wfview;
		// 2026-11-29: was the selected and the other one)
		int r;

		if (dl < 1) {
			civ_ack(f, from, false);
			return;
		}
		r = d[0] == 0 ? 0 : 1;
		if (dl == 1) {
			out[0] = d[0];
			if (k == K_FREQ_RX) {
				freq_bcd(f->rx[r].freq, out + 1);
				civ_reply(f, from, -1, c->bytes, c->n, out, 6);
			} else {
				out[1] = bcd1(f->rx[r].mode);
				out[2] = f->rx[r].data;
				out[3] = f->rx[r].filter;
				civ_reply(f, from, -1, c->bytes, c->n, out, 4);
			}
			return;
		}
		if (k == K_FREQ_RX && dl >= 6) {
			f->rx[r].freq = bcd_freq(d + 1, 5);
		} else if (k == K_MODE_RX) {
			f->rx[r].mode = (uint8_t)unbcd1(d[1]);
			if (dl >= 3)
				f->rx[r].data = d[2];
			if (dl >= 4)
				f->rx[r].filter = d[3];
		}
		civ_ack(f, from, true);
		return;
	}

	case K_FREQ_UNSEL:
	case K_MODE_UNSEL: {
		// 25 01 / 26 01: the unselected VFO of the selected receiver. fakerig keeps no
		// VFO B: it answers with the other receiver's, a plausible value (before: a
		// one-byte default the core could not decode)
		const int r = 1 - f->selected;

		if (dl == 0) {
			if (k == K_FREQ_UNSEL) {
				freq_bcd(f->rx[r].freq, out);
				civ_reply(f, from, -1, c->bytes, c->n, out, 5);
			} else {
				out[0] = bcd1(f->rx[r].mode);
				out[1] = f->rx[r].data;
				out[2] = f->rx[r].filter;
				civ_reply(f, from, -1, c->bytes, c->n, out, 3);
			}
			return;
		}
		if (k == K_FREQ_UNSEL && dl >= 5) {
			f->rx[r].freq = bcd_freq(d, 5);
		} else if (k == K_MODE_UNSEL) {
			f->rx[r].mode = (uint8_t)unbcd1(d[0]);
			if (dl >= 2)
				f->rx[r].data = d[1];
			if (dl >= 3)
				f->rx[r].filter = d[2];
		}
		civ_ack(f, from, k == K_MODE_UNSEL || dl >= 5);
		return;
	}

	case K_DATA_FILTER:
		if (dl == 0) {
			out[0] = f->rx[f->selected].data;
			out[1] = f->rx[f->selected].filter;
			civ_reply(f, from, -1, c->bytes, c->n, out, 2);
			return;
		}
		f->rx[f->selected].data = d[0];
		if (dl >= 2 && d[1] != 0)
			f->rx[f->selected].filter = d[1];
		civ_ack(f, from, true);
		return;

	case K_RXBYTE: {
		int r;
		size_t n;

		if (dl < 1) {
			civ_ack(f, from, false);
			return;
		}
		r = d[0] <= 1 ? d[0] : 0;
		if (dl == 1) {
			out[0] = (uint8_t)r;
			n = scope_setting(f, c->type, r, out + 1);
			civ_reply(f, from, -1, c->bytes, c->n, out, n + 1);
			return;
		}
		value_store(f, cmd, r, d + 1, dl - 1);
		civ_ack(f, from, true);
		return;
	}

	//
	// Memory channels: the IC-7610 / 785x / 7760 layout (the rig files' MemFormat):
	// channel (2 BCD), scan, frequency (5), mode, filter, data / tone mode, tone (3),
	// TSQL (3), name (10); FF after the channel for an empty one
	//
	case K_MEM: {
		// The group bytes first where the rig file has them (IC-705 / 7110: 2, IC-9700: 1);
		// d then points at the channel, as on the IC-7610 (2026-12-22)
		const size_t g = mem_group_len(f);
		const uint8_t *grp = d;
		const int ch = dl >= g + 2 ? unbcd2(d + g) : -1;
		struct mem *m;
		size_t n = 0;

		if (!mem_ch_ok(f, ch)) {
			civ_ack(f, from, false);
			return;
		}
		d += g;
		dl -= g;
		m = &f->mem[ch];
		for (size_t i = 0; i < g; i++)
			out[n++] = grp[i];	/* the group as asked, before the channel */
		if (dl > 2) {
			// A write of the whole channel
			m->used = d[2] != 0xff && dl >= 2 + 1 + 5 + 3;
			if (m->used) {
				m->freq = bcd_freq(d + 3, 5);
				m->mode = (uint8_t)unbcd1(d[8]);
				m->filter = d[9];
				m->data = (uint8_t)(d[10] >> 4);
				memset(m->name, 0, sizeof(m->name));
				m->raw_n = dl - 2 <= sizeof(m->raw) ? dl - 2 : 0;	/* given back as written */
				if (m->raw_n > 0)
					memcpy(m->raw, d + 2, m->raw_n);
				if (dl >= 27)
					memcpy(m->name, d + 17, 10);
			}
			civ_ack(f, from, true);
			return;
		}
		out[n++] = d[0];
		out[n++] = d[1];
		if (m->used && m->raw_n > 0 && n + m->raw_n <= sizeof(out)) {
			memcpy(out + n, m->raw, m->raw_n);	/* the record as a client wrote it */
			n += m->raw_n;
		} else if (!m->used) {
			out[n++] = 0xff;
		} else {
			out[n++] = 0x00;
			freq_bcd(m->freq, out + n);
			n += 5;
			out[n++] = bcd1(m->mode);
			out[n++] = m->filter;
			out[n++] = (uint8_t)(m->data << 4);
			out[n++] = 0x00;
			out[n++] = 0x08;
			out[n++] = 0x85;
			out[n++] = 0x00;
			out[n++] = 0x08;
			out[n++] = 0x85;
			for (size_t i = 0; i < 10; i++)
				out[n++] = m->name[i] != '\0' ? (uint8_t)m->name[i] : ' ';

			// As long as the rig file's record, a name field past the made-up part blank
			// (2026-12-22: the IC-705 / 7110 name is at 100-115, past the IC-7610 layout;
			// the IC-7610's own name is in the made-up part and stays)
			{
				const size_t made = n;

				for (size_t i = 0; i < f->def.n_memfmt; i++) {
					const struct rig_memfield *mf = &f->def.memfmt[i];
					const size_t start = (size_t)(mf->pos - 1);
					const size_t end = start + (size_t)mf->len;

					while (n < end && n < sizeof(out))
						out[n++] = 0x00;
					if (mf->spec == 'z' && start >= made && end <= sizeof(out))
						memset(out + start, ' ', (size_t)mf->len);
				}
			}
		}
		civ_reply(f, from, -1, c->bytes, c->n, out, n);
		return;
	}

	case K_MEM_MODE: {
		// As the IC-9700 (trace 2026-12-12): a channel selected puts the rig in memory
		// mode; a bare 08 is "memory mode" too (no read: it answers FB)
		if (dl >= 2) {
			const int ch = unbcd2(d);

			if (!mem_ch_ok(f, ch)) {	/* the rig file's range: channel 0 on the IC-705 / 7110 */
				civ_ack(f, from, false);
				return;
			}
			f->mem_sel = ch;
			f->mem_mode = true;
			civ_ack(f, from, true);
			return;
		}
		f->mem_mode = true;
		civ_ack(f, from, true);
		return;
	}

	case K_VFO_MODE:
		f->mem_mode = false;
		civ_ack(f, from, true);
		return;

	case K_MEM_WRITE: {
		struct mem *m = &f->mem[f->mem_sel];
		const struct rx_state *r = &f->rx[f->selected];

		// MW copies the VFO: refused in memory mode, as the IC-9700 did (FA)
		if (f->mem_mode) {
			civ_ack(f, from, false);
			return;
		}

		m->used = true;
		m->raw_n = 0;	/* MW: made from the VFO, the IC-7610 layout */
		m->freq = r->freq;
		m->mode = r->mode;
		m->filter = r->filter;
		m->data = r->data;
		say(f, "memory %d written: %llu Hz", f->mem_sel, (unsigned long long)r->freq);
		civ_ack(f, from, true);
		return;
	}

	case K_MEM_TO_VFO: {
		const struct mem *m = &f->mem[f->mem_sel];
		struct rx_state *r = &f->rx[f->selected];

		if (!m->used) {
			civ_ack(f, from, false);
			return;
		}
		r->freq = m->freq;
		r->mode = m->mode;
		r->filter = m->filter;
		r->data = m->data;
		say(f, "memory %d to VFO: %llu Hz", f->mem_sel, (unsigned long long)m->freq);
		civ_ack(f, from, true);
		return;
	}

	case K_FIXED_EDGE: {
		// 27 1E range edge: read (answer with low and high) or, with them, write
		const int range = dl >= 2 ? unbcd1(d[0]) : 0;
		const int edge = dl >= 2 ? unbcd1(d[1]) : 0;
		size_t n = 0;

		if (range < 1 || range > C_EDGE_RANGES || (size_t)range > f->def.n_edge_ranges || edge < 1 || edge > 4) {
			civ_ack(f, from, false);
			return;
		}
		if (dl >= 12) {
			f->edge[range - 1][edge - 1].low = bcd_freq(d + 2, 5);
			f->edge[range - 1][edge - 1].high = bcd_freq(d + 7, 5);
			say(f, "fixed edge %d.%d: %llu - %llu Hz", range, edge,
				(unsigned long long)f->edge[range - 1][edge - 1].low,
				(unsigned long long)f->edge[range - 1][edge - 1].high);
			civ_ack(f, from, true);
			return;
		}
		out[n++] = d[0];
		out[n++] = d[1];
		freq_bcd(f->edge[range - 1][edge - 1].low, out + n);
		n += 5;
		freq_bcd(f->edge[range - 1][edge - 1].high, out + n);
		n += 5;
		civ_reply(f, from, -1, c->bytes, c->n, out, n);
		return;
	}

	case K_BSR: {
		// 1A 01 band register: freq, mode, filter, data (high nibble) / tone type, tone
		// settings. The band a receiver is on answers with what it holds now: the selected
		// one first, then on a band group rig the other (an IC-9700 answers SUB's band with
		// SUB's state, core addition 49); a band never left, with its start in the usual
		// sideband
		const int band = dl >= 2 ? unbcd1(d[0]) : 0;
		const struct rx_state *sel = &f->rx[f->selected];
		const struct rx_state *oth = &f->rx[f->selected == 0 ? 1 : 0];
		uint64_t hz;
		uint8_t mode;
		uint8_t data;
		uint8_t filter;
		size_t n = 0;

		// A band code no band of the rig file has (an IC-9700: 00 and 04) is refused
		if (band < 1 || band >= C_BSR_CODES || dl > 2 || !bsr_known(f, band)) {
			civ_ack(f, from, false);
			return;
		}
		if (bsr_of(f, sel->freq) != band && group_rig(f) && bsr_of(f, oth->freq) == band)
			sel = oth;
		if (bsr_of(f, sel->freq) == band) {
			hz = sel->freq;
			mode = sel->mode;
			data = sel->data;
			filter = sel->filter;
		} else if (f->bsr[band].valid) {
			hz = f->bsr[band].freq;
			mode = f->bsr[band].mode;
			data = f->bsr[band].data;
			filter = f->bsr[band].filter;
		} else {
			hz = 0;
			for (size_t i = 0; i < f->def.n_bands && hz == 0; i++) {
				if (f->def.bands[i].bsr == band)
					hz = f->def.bands[i].start;
			}
			mode = hz < 10000000 ? 0 : 1;	/* LSB / USB */
			data = 0;
			filter = 1;
		}
		out[n++] = d[0];
		out[n++] = d[1];
		freq_bcd(hz, out + n);
		n += 5;
		out[n++] = bcd1(mode);
		out[n++] = filter;
		out[n++] = (uint8_t)((data & 0x0f) << 4);
		out[n++] = 0x00;	/* tone 88.5 Hz, TSQL 88.5 Hz */
		out[n++] = 0x08;
		out[n++] = 0x85;
		out[n++] = 0x00;
		out[n++] = 0x08;
		out[n++] = 0x85;
		// An IC-9700 answers band and register and then its memory fields from the
		// frequency on, 47 bytes (MemFormat f-v: i data, j duplex / tone mode, m, n tone, o
		// TSQL, p q DTCS, r, s offset, t u v call signs; libx6100_app addition 61): from
		// the rig's present tone and duplex settings, the band's offset, blank call signs
		if (f->ic9700) {
			const struct value *vt = value_find(f, cmd_index(f, "Tone Squelch Type"), -1);
			const struct value *vd = value_find(f, cmd_index(f, "Split/Duplex"), -1);
			const struct value *tone = value_find(f, cmd_index(f, "Tone Frequency"), -1);
			const struct value *tsql = value_find(f, cmd_index(f, "TSQL Frequency"), -1);
			const int dup = vd != NULL && vd->len >= 1 ? (vd->d[0] == 0x12 ? 2 : vd->d[0] == 0x11 ? 1 : 0) : 0;
			const uint64_t u = band_offset(f, hz) / 100u;

			n = 9;	/* after the filter */
			out[n++] = bcd1(data);
			out[n++] = (uint8_t)((dup << 4) | (vt != NULL && vt->len >= 1 ? unbcd1(vt->d[0]) & 0x0f : 0));
			out[n++] = 0x00;
			for (int t = 0; t < 2; t++) {
				const struct value *tv = t == 0 ? tone : tsql;

				if (tv != NULL && tv->len >= 3) {
					memcpy(out + n, tv->d, 3);
				} else {
					out[n] = 0x00;
					out[n + 1] = 0x08;
					out[n + 2] = 0x85;
				}
				n += 3;
			}
			out[n++] = 0x00;
			out[n++] = 0x00;
			out[n++] = 0x23;
			out[n++] = 0x00;
			out[n++] = (uint8_t)((u % 10u) | ((u / 10u % 10u) << 4));
			out[n++] = (uint8_t)((u / 100u % 10u) | ((u / 1000u % 10u) << 4));
			out[n++] = (uint8_t)((u / 10000u % 10u) | ((u / 100000u % 10u) << 4));
			while (n < 2 + 47)
				out[n++] = ' ';
		}
		civ_reply(f, from, -1, c->bytes, c->n, out, n);
		return;
	}

	case K_MEM_CLEAR:
		f->mem[f->mem_sel].used = false;
		f->mem[f->mem_sel].raw_n = 0;
		say(f, "memory %d cleared", f->mem_sel);
		civ_ack(f, from, true);
		return;

	case K_SWAP: {
		const struct rx_state t = f->rx[0];

		f->rx[0].freq = f->rx[1].freq;
		f->rx[0].mode = f->rx[1].mode;
		f->rx[0].data = f->rx[1].data;
		f->rx[0].filter = f->rx[1].filter;
		f->rx[1].freq = t.freq;
		f->rx[1].mode = t.mode;
		f->rx[1].data = t.data;
		f->rx[1].filter = t.filter;
		civ_ack(f, from, true);
		return;
	}

	case K_EQUAL:
		f->rx[1 - f->selected].freq = f->rx[f->selected].freq;
		f->rx[1 - f->selected].mode = f->rx[f->selected].mode;
		f->rx[1 - f->selected].filter = f->rx[f->selected].filter;
		civ_ack(f, from, true);
		return;

	case K_DW_OFF:
	case K_DW_ON:
		f->dual_watch = k == K_DW_ON;
		civ_ack(f, from, true);
		return;

	case K_MAIN_SELECT:
	case K_SUB_SELECT:
		// A band group rig with dual watch off is MAIN alone: SUB cannot be selected (FA)
		if (k == K_SUB_SELECT && group_rig(f) && !f->dual_watch) {
			civ_ack(f, from, false);
			return;
		}
		f->selected = k == K_SUB_SELECT ? 1 : 0;
		civ_ack(f, from, true);
		return;

	case K_DW:
	case K_SEL_BAND:
	case K_SCOPE_RX:
	case K_SCOPE_DUAL:
	case K_SCOPE_ON:
	case K_SCOPE_OUTPUT: {
		int *ip = NULL;
		bool *bp = NULL;

		switch (k) {
		case K_DW: bp = &f->dual_watch; break;
		case K_SEL_BAND: ip = &f->selected; break;
		case K_SCOPE_RX: ip = &f->scope_rx; break;
		case K_SCOPE_DUAL: bp = &f->scope_dual; break;
		case K_SCOPE_ON: bp = &f->scope_on; break;
		default: bp = &f->scope_output; break;
		}
		if (dl == 0) {
			out[0] = (uint8_t)(ip != NULL ? *ip : (*bp ? 1 : 0));
			civ_reply(f, from, -1, c->bytes, c->n, out, 1);
			return;
		}
		if (k == K_SEL_BAND && d[0] != 0 && group_rig(f) && !f->dual_watch) {
			civ_ack(f, from, false);	/* MAIN alone: no SUB to select */
			return;
		}
		if (ip != NULL)
			*ip = d[0] != 0 ? 1 : 0;
		else
			*bp = d[0] != 0;
		if (k == K_DW && group_rig(f) && !f->dual_watch)
			f->selected = 0;	/* dual watch off: MAIN alone */
		civ_ack(f, from, true);
		return;
	}

	case K_S_METER:
	case K_TX_METER:
	case K_VD_METER:
	case K_ID_METER:
		bcd2(meter_value(f, k, c->type, rx), out);
		civ_reply(f, from, prefix, c->bytes, c->n, out, 2);
		return;

	case K_TRANSMIT:
		if (dl == 0) {
			out[0] = f->transmit ? 1 : 0;
			civ_reply(f, from, -1, c->bytes, c->n, out, 1);
			return;
		}
		if (f->transmit != (d[0] != 0))
			say(f, "PTT %s", d[0] != 0 ? "on" : "off");
		f->transmit = d[0] != 0;
		civ_ack(f, from, true);
		return;

	case K_GENERIC:
	default: {
		const int key = c->cmd29 ? rx : -1;
		const struct value *v;
		size_t n;

		if (dl > 0) {
			value_store(f, cmd, key, d, dl);
			// What the rig would key or play, on the console
			if (strcmp(c->type, "Send CW") == 0 && !(dl == 1 && d[0] == 0xff))
				say(f, "CW: %.*s", (int)dl, (const char *)d);
			else if (strcmp(c->type, "Send CW") == 0)
				say(f, "CW stopped");
			else if (strcmp(c->type, "Voice TX Memory") == 0 && d[0] == 0)
				say(f, "voice TX stopped");
			else if (strcmp(c->type, "Voice TX Memory") == 0)
				say(f, "voice TX T%d", unbcd1(d[0]));
			civ_ack(f, from, true);
			return;
		}
		if (!c->get) {
			civ_ack(f, from, true);	/* an action without a value */
			return;
		}
		v = value_find(f, cmd, key);
		if (v != NULL) {
			memcpy(out, v->d, v->len);
			n = v->len;
		} else {
			n = default_value(f, c->type, c->bytes, c->n, out);
		}
		civ_reply(f, from, c->cmd29 ? prefix : -1, c->bytes, c->n, out, n);
		return;
	}
	}
}

// One UDP payload of CI-V: split on FD, check FE FE and the address. An IC-9700 syncs on
// one FE (the count is not checked), takes a frame of 0x80 bytes at most and drops one
// shorter than 4 bytes at its FD
static void handle_civ_data(struct fakerig *f, const uint8_t *b, size_t len)
{
	size_t start = 0;

	for (size_t i = 0; i < len; i++) {
		size_t n;
		size_t pre;

		if (b[i] != 0xfd)
			continue;
		// A run of FE before the frame (power on: up to 150) is the preamble
		while (i - start >= 3 && b[start] == 0xfe && b[start + 1] == 0xfe && b[start + 2] == 0xfe)
			start++;
		n = i + 1 - start;
		pre = f->ic9700 && n >= 1 && b[start] == 0xfe && (n < 2 || b[start + 1] != 0xfe) ? 1 : 2;
		if (f->ic9700 && (n < 4 || n > 0x80)) {
			start = i + 1;
			continue;
		}
		if (n >= pre + 3 && b[start] == 0xfe && b[start + pre - 1] == 0xfe &&
				(b[start + pre] == (uint8_t)f->def.civ_address || b[start + pre] == 0x00)) {
			const struct rx_state was = f->rx[f->selected];
			const int was_selected = f->selected;

			handle_command(f, b[start + pre + 1], b + start + pre + 2, n - pre - 3);
			bsr_follow(f, &was, was_selected);
		}
		start = i + 1;
	}
}

//
// Control stream
//

static void reset_client(struct fakerig *f, const char *why)
{
	if (f->client)
		say(f, "client gone (%s)", why);
	f->client = false;
	f->stats.civ_open = false;
	f->stats.audio_open = false;
	f->audio_ok = false;
	f->stats.client = false;
	for (int i = 0; i < FAKERIG_STREAMS; i++) {
		f->st[i].have_peer = false;
		f->st[i].seq = 0;
		f->st[i].ping_seq = 0;
		f->st[i].send_seq_b = 0;
		f->st[i].t_ping = 0;
	}
}

static bool login_ok(const struct fakerig *f, const uint8_t *b)
{
	uint8_t want[PASSCODE_MAX];
	size_t n;

	if (f->o.user == NULL && f->o.pass == NULL)
		return true;
	memset(want, 0, sizeof(want));
	n = passcode_encode(f->o.user != NULL ? f->o.user : "", want);
	if (memcmp(b + 0x40, want, n) != 0 || (n < PASSCODE_MAX && b[0x40 + n] != 0))
		return false;
	memset(want, 0, sizeof(want));
	n = passcode_encode(f->o.pass != NULL ? f->o.pass : "", want);
	return memcmp(b + 0x50, want, n) == 0 && (n == PASSCODE_MAX || b[0x50 + n] == 0);
}

static void send_capabilities(struct fakerig *f)
{
	uint8_t p[PROTO_CAPABILITIES_SIZE + PROTO_RADIO_CAP_SIZE];
	uint8_t *e = p + PROTO_CAPABILITIES_SIZE;
	uint8_t q[PROTO_CONNINFO_SIZE];

	hdr(f, ST_CONTROL, p, sizeof(p), 0);
	proto_put_le16(p + 0x40, 1);
	proto_put_le16(e + 0x07, C_COMMONCAP);
	memcpy(e + 0x0a, "\x00\x90\xc7\x46\x52\x47", 6);	/* MAC */
	memcpy(e + 0x10, f->def.model, strnlen(f->def.model, 32));
	memcpy(e + 0x30, "ICOM_VAUDIO", 11);
	e[0x52] = (uint8_t)f->def.civ_address;
	proto_put_le16(e + 0x53, 0x8b);		/* RX sample rates */
	proto_put_le16(e + 0x55, 0x8b);		/* TX sample rates: TX available */
	proto_put_be32(e + 0x5a, 115200);
	send_raw(f, ST_CONTROL, p, sizeof(p), true);

	hdr(f, ST_CONTROL, q, sizeof(q), 0);
	proto_put_le16(q + 0x27, C_COMMONCAP);
	memcpy(q + 0x2a, "\x00\x90\xc7\x46\x52\x47", 6);
	memcpy(q + 0x40, f->def.model, strnlen(f->def.model, 32));
	send_raw(f, ST_CONTROL, q, sizeof(q), true);	/* busy = 0: available */
}

static void handle_control(struct fakerig *f, const uint8_t *b, size_t len)
{
	uint8_t p[PROTO_CONNINFO_SIZE];

	if (len == PROTO_LOGIN_SIZE) {
		const bool ok = login_ok(f, b);

		hdr(f, ST_CONTROL, p, PROTO_LOGIN_RESPONSE_SIZE, 0);
		memcpy(p + 0x1a, b + 0x1a, 2);
		f->token = 0x10000000u + (uint32_t)rnd(f);
		proto_put_le32(p + 0x1c, f->token);
		memcpy(p + 0x40, "FTTH", 4);
		if (!ok) {
			proto_put_le32(p + 0x30, 0xfeffffffu);
			f->stats.logins_refused++;
			say(f, "login refused (wrong username or password)");
		} else {
			f->stats.logins++;
			say(f, "login");
		}
		send_raw(f, ST_CONTROL, p, PROTO_LOGIN_RESPONSE_SIZE, true);
	} else if (len == PROTO_TOKEN_SIZE && b[0x15] == 0x02) {
		send_capabilities(f);
	} else if (len == PROTO_TOKEN_SIZE && b[0x15] == 0x05) {
		hdr(f, ST_CONTROL, p, PROTO_TOKEN_SIZE, 0);
		p[0x14] = 0x02;
		p[0x15] = 0x05;
		memcpy(p + 0x1a, b + 0x1a, 2);
		proto_put_le32(p + 0x1c, f->token);
		send_raw(f, ST_CONTROL, p, PROTO_TOKEN_SIZE, true);
	} else if (len == PROTO_TOKEN_SIZE && b[0x15] == 0x01) {
		reset_client(f, "token removed");
	} else if (len == PROTO_CONNINFO_SIZE && b[0x15] == 0x03) {
		f->rx_codec = b[0x72];
		f->tx_codec = b[0x73];
		f->tx_rate = proto_get_be32(b + 0x78);
		f->rx_rate = proto_get_be32(b + 0x74);
		f->audio_ok = f->rx_codec == 0x01 || f->rx_codec == 0x02 || f->rx_codec == 0x04 ||
			f->rx_codec == 0x08 || f->rx_codec == 0x10 || f->rx_codec == 0x20;
		if (f->rx_rate != 8000 && f->rx_rate != 16000 && f->rx_rate != 24000 && f->rx_rate != 48000)
			f->audio_ok = false;
		f->stats.rx_codec = f->rx_codec;
		f->stats.rx_rate = f->rx_rate;
		f->client = true;
		f->stats.client = true;
		say(f, "streams requested: RX codec 0x%02x at %u Hz, TX codec 0x%02x%s", f->rx_codec,
			(unsigned int)f->rx_rate, f->tx_codec, f->audio_ok ? "" : " (RX codec not one an Icom radio sends: no audio)");

		hdr(f, ST_CONTROL, p, PROTO_STATUS_SIZE, 0);
		proto_put_be16(p + 0x42, f->st[ST_CIV].port);
		proto_put_be16(p + 0x46, f->st[ST_AUDIO].port);
		send_raw(f, ST_CONTROL, p, PROTO_STATUS_SIZE, true);
	}
}

//
// Packets common to all streams; the rest per stream
//

static void handle_packet(struct fakerig *f, int sid, const uint8_t *b, size_t len)
{
	const uint16_t type = proto_get_le16(b + PROTO_OFF_TYPE);
	struct stream *s = &f->st[sid];
	uint8_t p[PROTO_PING_SIZE];

	s->client_id = proto_get_le32(b + PROTO_OFF_SENTID);

	if (len == PROTO_CONTROL_SIZE && type == PROTO_TYPE_AREYOUTHERE) {
		hdr(f, sid, p, PROTO_CONTROL_SIZE, PROTO_TYPE_IAMHERE);
		send_raw(f, sid, p, PROTO_CONTROL_SIZE, false);
		if (s->t_ping == 0)
			s->t_ping = now_ms() + C_PING_MS;
		if (sid == ST_AUDIO)
			f->stats.audio_open = true;
		return;
	}
	if (len == PROTO_CONTROL_SIZE && type == PROTO_TYPE_READY) {
		hdr(f, sid, p, PROTO_CONTROL_SIZE, PROTO_TYPE_READY);
		send_raw(f, sid, p, PROTO_CONTROL_SIZE, false);
		return;
	}
	if (len == PROTO_CONTROL_SIZE && type == PROTO_TYPE_DISCONNECT) {
		if (sid == ST_CONTROL)
			reset_client(f, "disconnect");
		else
			s->have_peer = false;
		if (sid == ST_CIV)
			f->stats.civ_open = false;
		if (sid == ST_AUDIO)
			f->stats.audio_open = false;
		return;
	}
	if (len == PROTO_PING_SIZE && type == PROTO_TYPE_PING) {
		if (b[PROTO_OFF_PING_REPLY] == 0) {
			memcpy(p, b, PROTO_PING_SIZE);
			proto_put_le32(p + PROTO_OFF_SENTID, C_SRV_ID + (uint32_t)sid);
			proto_put_le32(p + PROTO_OFF_RCVDID, s->client_id);
			p[PROTO_OFF_PING_REPLY] = 0x01;
			send_raw(f, sid, p, PROTO_PING_SIZE, false);
		}
		return;
	}
	if (type == PROTO_TYPE_RETRANSMIT || len == PROTO_CONTROL_SIZE)
		return;	/* retransmit requests and idles: nothing is ever lost on loopback */

	switch (sid) {
	case ST_CONTROL:
		handle_control(f, b, len);
		break;
	case ST_CIV:
		if (len == PROTO_OPENCLOSE_SIZE) {
			// The client repeats "open" until CI-V data flows: log changes only
			const bool open = b[0x15] == 0x04;

			if (open != f->stats.civ_open)
				say(f, "CI-V %s", open ? "open" : "closed");
			f->stats.civ_open = open;
		} else if (len > 0x15 && b[0x10] == 0xc1) {
			size_t n = proto_get_le16(b + 0x11);

			if (n > len - 0x15)
				n = len - 0x15;
			handle_civ_data(f, b + 0x15, n);
		}
		break;
	case ST_AUDIO:
		if (len > 0x18)
			f->stats.audio_bytes_in += (uint32_t)(len - 0x18);
		if (len > 0x18 && f->txrec != NULL) {	/* the core sends TX audio while keyed only */
			fwrite(b + 0x18, 1, len - 0x18, f->txrec);
			f->txrec_bytes += (uint32_t)(len - 0x18);
		}
		break;
	default:
		break;
	}
}

//
// Scope: one row of the receiver's spectrum, sent as Scope Wave Data sequences
//

static int station(int64_t off_hz, int64_t at_hz, int width_hz, int level)
{
	const int64_t d = off_hz > at_hz ? off_hz - at_hz : at_hz - off_hz;

	if (d >= width_hz)
		return 0;
	return (int)(level - level * d / width_hz);
}

static void send_scope_row(struct fakerig *f, int rx, int64_t t)
{
	uint8_t bins[1024];
	const int def_len = f->def.spect_len_max > 0 ? f->def.spect_len_max : 689;
	const int len = def_len < (int)sizeof(bins) ? def_len : (int)sizeof(bins);	/* from the rig file */
	const int amp_max = f->def.spect_amp_max > 0 ? f->def.spect_amp_max : 200;
	const int chunks = (len + C_SCOPE_CHUNK - 1) / C_SCOPE_CHUNK;
	const int seq_max = chunks + 1;
	uint8_t setting[C_VALUE_MAX] = { 0 };	/* a client can have stored fewer bytes than read here */
	uint8_t fr[16 + C_SCOPE_CHUNK + 32];
	uint64_t half;
	uint64_t center = f->rx[rx].freq;
	uint64_t lo;
	uint64_t hi;
	bool fixed;

	scope_setting(f, "Scope Span", rx, setting);
	half = bcd_freq(setting, 5);
	if (half == 0)
		half = 25000;
	scope_setting(f, "Scope Mode", rx, setting);
	fixed = setting[0] != 0;

	// FIX / SCROLL: the selected edge (Scope Edge, 1-4) of the range the VFO is in, as
	// the rig; else (or no edge known) the span round the VFO
	lo = center - half;
	hi = center + half;
	if (fixed) {
		const int range = rigfile_edge_range(&f->def, center);
		const int edge = scope_byte(f, "Scope Edge", rx);

		if (range >= 1 && range <= C_EDGE_RANGES && edge >= 1 && edge <= 4 && f->edge[range - 1][edge - 1].low != 0) {
			lo = f->edge[range - 1][edge - 1].low;
			hi = f->edge[range - 1][edge - 1].high;
		}
	}

	//
	// Noise floor and a few stations around the VFO, one drifting slowly; REF moves
	// the trace (2 steps per dB on a 200 step scale), HOLD sends the last row again
	//
	if (scope_byte(f, "Scope Hold", rx) == 0 || !f->rx[rx].have_bins) {
		const int shift = scope_ref_tenths(f, rx) / 5;

		for (int i = 0; i < len && i < (int)sizeof(bins); i++) {
			const int64_t off = (int64_t)(lo + (hi - lo) * (uint64_t)i / (uint64_t)len) - (int64_t)center;
			const int64_t drift = (t / 40) % 30000 - 15000;
			int a = 14 + (int)(rnd(f) % 12);

			a += station(off, -18000, 1300, 85 + (rx == 1 ? -20 : 0));
			a += station(off, -6200, 180, 140);
			a += station(off, 3500, 1200, 110);
			a += station(off, 11000, 900, 70);
			a += station(off, drift, 150, 95);
			a += shift;
			if (a > amp_max)
				a = amp_max;
			if (a < 0)
				a = 0;
			if (f->scope_gap_pct > 0 && i >= len * (100 - f->scope_gap_pct) / 100)
				a = 0;	/* no data at the top of the span */
			f->rx[rx].bins[i] = (uint8_t)a;
		}
		f->rx[rx].have_bins = true;
	}
	memcpy(bins, f->rx[rx].bins, sizeof(bins));
	if (f->scope_tx_zero && f->transmit)
		memset(bins, 0, sizeof(bins));	/* as an IC-7110 sends while transmitting: zero but for its own signal (2026-12-24) */
	if (f->scope_tx_zero && f->transmit)
		for (int i = len / 2 - 1; i <= len / 2 + 1 && i >= 0 && i < (int)sizeof(bins); i++)
			bins[i] = 120;

	for (int seq = 1; seq <= seq_max; seq++) {
		size_t k = 0;

		fr[k++] = 0xfe;
		fr[k++] = 0xfe;
		fr[k++] = C_CONTROLLER;
		fr[k++] = (uint8_t)f->def.civ_address;
		fr[k++] = 0x27;
		fr[k++] = 0x00;
		fr[k++] = (uint8_t)rx;
		fr[k++] = bcd1(seq);
		fr[k++] = bcd1(seq_max);
		if (seq == 1) {
			fr[k++] = fixed ? 0x01 : 0x00;
			if (fixed) {
				freq_bcd(lo, fr + k);
				freq_bcd(hi, fr + k + 5);
			} else {
				freq_bcd(center, fr + k);
				freq_bcd(half, fr + k + 5);
			}
			k += 10;
			fr[k++] = 0x00;	/* in range */
		} else {
			const int from = (seq - 2) * C_SCOPE_CHUNK;
			const int n = len - from < C_SCOPE_CHUNK ? len - from : C_SCOPE_CHUNK;

			memcpy(fr + k, bins + from, (size_t)n);
			k += (size_t)n;
		}
		fr[k++] = 0xfd;
		civ_send(f, fr, k);
	}
	f->stats.scope_rows_sent++;
}

static void run_scope(struct fakerig *f, int64_t t)
{
	if (!f->stats.civ_open || !f->scope_on || !f->scope_output || f->gateway != 0)	/* gateway: dead scope */
		return;
	for (int rx = 0; rx < 2 && rx < (f->def.receivers > 0 ? f->def.receivers : 1); rx++) {
		uint8_t speed[C_VALUE_MAX] = { 0 };
		int64_t period;

		if (f->stats.standby || (!f->scope_dual && rx != f->scope_rx))	/* standby: no scope */
			continue;
		scope_setting(f, "Scope Speed", rx, speed);
		period = speed[0] == 0 ? 50 : (speed[0] == 1 ? 100 : 200);
		if (t < f->rx[rx].t_scope)
			continue;
		f->rx[rx].t_scope = t + period;
		send_scope_row(f, rx, t);
	}
}

//
// RX audio: noise plus CW on MAIN (at the CW pitch, "CQ" keyed), a 500 Hz tone on SUB
//

static float cw_key(uint64_t sample, uint32_t rate)
{
	// "-.-. --.-" at about 18 WPM (66 ms per dot), then a pause
	static const char C_PATTERN[] = "11101011101000" "1110111010111" "0000000000";	/* letter gap 3, word 7+ */
	const uint64_t dot = rate / 15;
	const size_t at = (size_t)((sample / dot) % (sizeof(C_PATTERN) - 1));

	return C_PATTERN[at] == '1' ? 1.0f : 0.0f;
}

static float noise(struct fakerig *f)
{
	return ((float)(rnd(f) % 2001) - 1000.0f) / 1000.0f;
}

static float af_gain(struct fakerig *f, int rx)
{
	const int cmd = cmd_index(f, "AF Gain");
	const struct value *v = cmd >= 0 ? value_find(f, cmd, rx) : NULL;

	if (cmd >= 0 && v == NULL)
		v = value_find(f, cmd, -1);
	return v != NULL && v->len >= 2 ? (float)unbcd2(v->d) / 128.0f : 100.0f / 128.0f;
}

// The CW tone on MAIN at the rig's CW Pitch (as a rig: 0-255 is 300-900 Hz), so a CW
// decoder listening at that pitch hears it (2026-11-29: a fixed 700 Hz)
static double cw_pitch_hz(struct fakerig *f)
{
	const int cmd = cmd_index(f, "CW Pitch");
	const struct value *v = cmd >= 0 ? value_find(f, cmd, -1) : NULL;
	const double level = v != NULL && v->len >= 2 ? (double)unbcd2(v->d) : 128.0;

	return 600.0 / 255.0 * level + 300.0;
}

static uint8_t ulaw_encode(int16_t s)
{
	const int bias = 0x84;
	int sign = (s >> 8) & 0x80;
	int v = sign != 0 ? -(int)s : (int)s;
	int exp = 7;

	if (v > 32635)
		v = 32635;
	v += bias;
	for (int mask = 0x4000; (v & mask) == 0 && exp > 0; mask >>= 1)
		exp--;
	return (uint8_t)~(sign | exp << 4 | ((v >> (exp + 3)) & 0x0f));
}

static size_t put_sample(uint8_t codec, float v, uint8_t *out)
{
	int16_t s;

	if (v > 1.0f)
		v = 1.0f;
	if (v < -1.0f)
		v = -1.0f;
	s = (int16_t)(v * 32767.0f);
	switch (codec) {
	case 0x04:
	case 0x10:
		out[0] = (uint8_t)(s & 0xff);
		out[1] = (uint8_t)((uint16_t)s >> 8);
		return 2;
	case 0x02:
	case 0x08:
		out[0] = (uint8_t)(128 + (int)(v * 127.0f));
		return 1;
	default:
		out[0] = ulaw_encode(s);
		return 1;
	}
}

static void send_audio_block(struct fakerig *f)
{
	const uint32_t rate = f->rx_rate;
	const size_t frames = rate * C_AUDIO_PERIOD_MS / 1000;
	const bool stereo = f->rx_codec == 0x08 || f->rx_codec == 0x10 || f->rx_codec == 0x20;
	const size_t bps = (f->rx_codec == 0x04 || f->rx_codec == 0x10) ? 2 : 1;
	const float g_main = af_gain(f, 0);
	const float g_sub = af_gain(f, 1);
	const double pitch = cw_pitch_hz(f);
	uint8_t block[48000 / 50 * 2 * 2];
	size_t n = 0;

	for (size_t i = 0; i < frames; i++) {
		const uint64_t at = f->audio_pos + i;
		const double t = (double)at / rate;
		float m = 0.03f * noise(f) + 0.25f * cw_key(at, rate) * (float)sin(2.0 * C_PI * pitch * t);
		float s = 0.03f * noise(f) + 0.15f * (float)sin(2.0 * C_PI * 500.0 * t);

		// A WAV playing on a receiver (2026-12-24): in place of its sound, then back
		if (f->wav_rx >= 0 && f->wav != NULL) {
			const double pos = (double)(at - f->wav_from) * f->wav_rate / rate;
			const size_t k = (size_t)pos;

			if (k + 1 < f->wav_n) {
				const double frac = pos - (double)k;
				const float v = (float)(((1.0 - frac) * f->wav[k] + frac * f->wav[k + 1]) / 32768.0);

				if (f->wav_rx == 0)
					m = v;
				else
					s = v;
			} else {
				f->wav_rx = -1;	/* played */
			}
		}
		m *= g_main;
		s *= g_sub;
		if (f->transmit) {
			m = 0.0f;
			s = 0.0f;
		}
		if (stereo) {
			n += put_sample(f->rx_codec, m, block + n);
			n += put_sample(f->rx_codec, f->dual_watch ? s : 0.0f, block + n);
		} else {
			n += put_sample(f->rx_codec, f->selected == 0 ? m : s, block + n);
		}
	}
	f->audio_pos += frames;

	//
	// Out in packets of whole frames, each at most C_AUDIO_MAX_PAYLOAD bytes
	//
	{
		const size_t frame_bytes = bps * (stereo ? 2 : 1);
		const size_t per = C_AUDIO_MAX_PAYLOAD / frame_bytes * frame_bytes;

		for (size_t off = 0; off < n; off += per) {
			const size_t len = n - off < per ? n - off : per;
			uint8_t p[0x18 + C_AUDIO_MAX_PAYLOAD];

			hdr(f, ST_AUDIO, p, 0x18 + len, 0);
			proto_put_le16(p + 0x10, len == 0xa0 ? 0x9781 : 0x0080);
			proto_put_be16(p + 0x12, ++f->st[ST_AUDIO].send_seq_b);
			proto_put_be16(p + 0x16, (uint16_t)len);
			memcpy(p + 0x18, block + off, len);
			send_raw(f, ST_AUDIO, p, 0x18 + len, true);
			f->stats.audio_packets_sent++;
		}
	}
}

static void run_audio(struct fakerig *f, int64_t t)
{
	if (!f->client || !f->audio_ok || !f->st[ST_AUDIO].have_peer || f->stats.standby)	/* standby: no audio */
		return;
	if (f->t_audio == 0)
		f->t_audio = t;
	for (int catch_up = 0; t >= f->t_audio && catch_up < 5; catch_up++) {
		send_audio_block(f);
		f->t_audio += C_AUDIO_PERIOD_MS;
	}
	if (t >= f->t_audio)
		f->t_audio = t + C_AUDIO_PERIOD_MS;	/* too far behind: skip ahead */
}

//
// Timers
//

static void run_timers(struct fakerig *f, int64_t t)
{
	for (int i = 0; i < FAKERIG_STREAMS; i++) {
		struct stream *s = &f->st[i];
		uint8_t p[PROTO_PING_SIZE];

		if (!s->have_peer || s->t_ping == 0 || t < s->t_ping)
			continue;
		hdr(f, i, p, PROTO_PING_SIZE, PROTO_TYPE_PING);
		proto_put_le16(p + PROTO_OFF_SEQ, s->ping_seq++);
		p[PROTO_OFF_PING_REPLY] = 0x00;
		proto_put_le32(p + PROTO_OFF_PING_TIME, day_ms());
		send_raw(f, i, p, PROTO_PING_SIZE, false);
		s->t_ping = t + C_PING_MS;
	}

	if (t >= f->t_meter) {
		f->t_meter = t + C_METER_MS;
		for (int rx = 0; rx < 2; rx++) {
			const int base = rx == 0 ? 70 : 45;
			int v = f->rx[rx].s_meter + (int)(rnd(f) % 21) - 10;

			v += (base - v) / 4;
			f->rx[rx].s_meter = v < 0 ? 0 : (v > 241 ? 241 : v);
		}
	}

	run_scope(f, t);
	run_audio(f, t);
}

//
// Public
//

int fakerig_open(struct fakerig **out, const struct fakerig_opts *o, char *err, size_t err_size)
{
	struct fakerig *f = calloc(1, sizeof(*f));
	const char *addr = o->bind_addr != NULL ? o->bind_addr : "127.0.0.1";

	*out = NULL;
	if (f == NULL) {
		snprintf(err, err_size, "out of memory");
		return -1;
	}
	f->o = *o;
	pthread_mutex_init(&f->lock, NULL);
	f->wav_rx = -1;
	for (int i = 0; i < FAKERIG_STREAMS; i++)
		f->st[i].fd = -1;

	if (rigfile_load(&f->def, o->rig_path, err, err_size) != 0) {
		fakerig_close(f);
		return -1;
	}
	for (size_t i = 0; i < f->def.n_cmds; i++)
		f->kind[i] = kind_of(f->def.cmds[i].type);
	f->ic9700 = strcmp(f->def.model, "IC-9700") == 0;	/* its firmware's refusals and framing */

	for (int i = 0; i < FAKERIG_STREAMS; i++) {
		const uint16_t port = o->port != 0 ? (uint16_t)(o->port + i) : 0;

		if (open_socket(&f->st[i], addr, port) != 0) {
			snprintf(err, err_size, "cannot bind %s:%u: %s", addr, (unsigned int)port, strerror(errno));
			fakerig_close(f);
			return -1;
		}
	}

	//
	// A rig fresh from reset: MAIN on 20 m FT8, SUB on 40 m, both USB FIL1
	//
	f->rand_state = (uint32_t)now_ms();
	f->rx[0].freq = 14074000;
	f->rx[1].freq = 7074000;
	for (int rx = 0; rx < 2; rx++) {
		f->rx[rx].mode = 1;
		f->rx[rx].filter = 1;
		f->rx[rx].s_meter = rx == 0 ? 70 : 45;
	}
	f->scope_on = true;

	// A band group rig (IC-9700): MAIN on 2 m, SUB on 70 cm, both FM, dual watch on
	if (group_rig(f)) {
		f->rx[0].freq = 145500000;
		f->rx[1].freq = 435000000;
		f->rx[0].mode = 5;
		f->rx[1].mode = 5;
		f->dual_watch = true;
	}

	//
	// A few memory channels to show; the rest empty
	//
	{
		static const struct {
			int ch;
			uint64_t hz;
			uint8_t mode;
			uint8_t data;
			const char *name;
		} C_MEMS[] = {
			{ 1, 14074000, 1, 1, "FT8 20M" }, { 2, 7074000, 1, 1, "FT8 40M" },
			{ 3, 3573000, 1, 1, "FT8 80M" }, { 10, 14200000, 1, 0, "SSB 20M" },
			{ 11, 7030000, 3, 0, "CW 40M" },
		};

		for (size_t i = 0; i < sizeof(C_MEMS) / sizeof(C_MEMS[0]); i++) {
			struct mem *m = &f->mem[C_MEMS[i].ch];

			m->used = true;
			m->freq = C_MEMS[i].hz;
			m->mode = C_MEMS[i].mode;
			m->filter = 1;
			m->data = C_MEMS[i].data;
			snprintf(m->name, sizeof(m->name), "%s", C_MEMS[i].name);
		}
		f->mem_sel = 1;
	}

	//
	// Fixed edges: in each range, 300 kHz from its bottom (edge 1), then 50, 100 and
	// 150 kHz higher (edges 2-4), within the range
	//
	for (size_t r = 0; r < f->def.n_edge_ranges && r < C_EDGE_RANGES; r++) {
		uint64_t lo;
		uint64_t hi;

		if (!rigfile_edge_range_hz(&f->def, (int)r + 1, &lo, &hi))
			continue;
		for (int e = 0; e < 4; e++) {
			const uint64_t from = lo + (uint64_t)e * 50000u;
			const uint64_t to = from + 300000u < hi ? from + 300000u : hi;

			f->edge[r][e].low = from < to ? from : lo;
			f->edge[r][e].high = to;
		}
	}
	*out = f;
	return 0;
}

void fakerig_close(struct fakerig *f)
{
	if (f == NULL)
		return;
	for (int i = 0; i < FAKERIG_STREAMS; i++) {
		if (f->st[i].fd >= 0)
			close(f->st[i].fd);
	}
	pthread_mutex_destroy(&f->lock);
	free(f->wav);
	free(f);
}

uint16_t fakerig_port(const struct fakerig *f, int stream)
{
	return stream >= 0 && stream < FAKERIG_STREAMS ? f->st[stream].port : 0;
}

const char *fakerig_model(const struct fakerig *f)
{
	return f->def.model;
}

void fakerig_step(struct fakerig *f, int timeout_ms)
{
	struct pollfd pfd[FAKERIG_STREAMS];
	int64_t t;

	for (int i = 0; i < FAKERIG_STREAMS; i++) {
		pfd[i].fd = f->st[i].fd;
		pfd[i].events = POLLIN;
		pfd[i].revents = 0;
	}
	if (timeout_ms > 10)
		timeout_ms = 10;	/* audio and scope timers run at 10 ms resolution */

	if (poll(pfd, FAKERIG_STREAMS, timeout_ms) > 0) {
		pthread_mutex_lock(&f->lock);
		for (int i = 0; i < FAKERIG_STREAMS; i++) {
			uint8_t b[PROTO_MAX_PACKET];
			struct sockaddr_in from;
			socklen_t fl = sizeof(from);
			ssize_t n;

			if (!(pfd[i].revents & POLLIN))
				continue;
			n = recvfrom(f->st[i].fd, b, sizeof(b), 0, (struct sockaddr *)(void *)&from, &fl);
			if (n < PROTO_CONTROL_SIZE)
				continue;
			f->st[i].peer = from;
			f->st[i].have_peer = true;
			handle_packet(f, i, b, (size_t)n);
		}
		pthread_mutex_unlock(&f->lock);
	}

	t = now_ms();
	pthread_mutex_lock(&f->lock);
	run_timers(f, t);
	pthread_mutex_unlock(&f->lock);
}

void fakerig_set_freq(struct fakerig *f, int receiver, uint64_t hz)
{
	if (receiver < 0 || receiver > 1)
		return;
	pthread_mutex_lock(&f->lock);
	f->rx[receiver].freq = hz;
	if (receiver == f->selected)
		civ_transceive_freq(f);
	pthread_mutex_unlock(&f->lock);
}

void fakerig_set_mode(struct fakerig *f, int receiver, int mode_reg)
{
	if (receiver < 0 || receiver > 1)
		return;
	pthread_mutex_lock(&f->lock);
	f->rx[receiver].mode = (uint8_t)mode_reg;
	if (receiver == f->selected)
		civ_transceive_mode(f);
	pthread_mutex_unlock(&f->lock);
}


// All-zero scope rows while transmitting, as an IC-7110 sends (2026-12-24, console scopetx)
void fakerig_set_scope_tx_zero(struct fakerig *f, bool on)
{
	pthread_mutex_lock(&f->lock);
	f->scope_tx_zero = on;
	pthread_mutex_unlock(&f->lock);
}
void fakerig_set_transmit(struct fakerig *f, bool on)
{
	pthread_mutex_lock(&f->lock);
	f->transmit = on;
	pthread_mutex_unlock(&f->lock);
}

void fakerig_set_scope_gap(struct fakerig *f, int pct)
{
	pthread_mutex_lock(&f->lock);
	f->scope_gap_pct = pct < 0 ? 0 : pct > 90 ? 90 : pct;
	pthread_mutex_unlock(&f->lock);
}

void fakerig_get_stats(struct fakerig *f, struct fakerig_stats *out)
{
	pthread_mutex_lock(&f->lock);
	*out = f->stats;
	for (int rx = 0; rx < 2; rx++) {
		out->freq_hz[rx] = f->rx[rx].freq;
		out->mode_reg[rx] = f->rx[rx].mode;
	}
	out->selected = f->selected;
	out->dual_watch = f->dual_watch;
	out->transmit = f->transmit;
	out->scope_on = f->scope_on;
	out->scope_dual = f->scope_dual;
	out->scope_rx = f->scope_rx;
	for (int rx = 0; rx < 2; rx++) {
		out->scope_ref[rx] = scope_ref_tenths(f, rx);
		out->scope_hold[rx] = scope_byte(f, "Scope Hold", rx) != 0;
		out->scope_mode[rx] = scope_byte(f, "Scope Mode", rx);
	}
	pthread_mutex_unlock(&f->lock);
}

void fakerig_select(struct fakerig *f, int receiver)
{
	if (receiver < 0 || receiver > 1)
		return;
	pthread_mutex_lock(&f->lock);
	f->selected = receiver;
	pthread_mutex_unlock(&f->lock);
}

void fakerig_print_values(struct fakerig *f, FILE *out)
{
	pthread_mutex_lock(&f->lock);
	for (size_t i = 0; i < f->n_values; i++) {
		const struct value *v = &f->values[i];

		fprintf(out, "  %s%s:", f->def.cmds[v->cmd].type, v->rx < 0 ? "" : (v->rx == 0 ? " MAIN" : " SUB"));
		for (size_t k = 0; k < v->len; k++)
			fprintf(out, " %02x", v->d[k]);
		fprintf(out, "\n");
	}
	fflush(out);
	pthread_mutex_unlock(&f->lock);
}

bool fakerig_value(struct fakerig *f, const char *type, int rx, uint8_t *out, size_t size, size_t *len)
{
	const struct value *v;
	bool found = false;

	pthread_mutex_lock(&f->lock);
	v = value_find(f, cmd_index(f, type), rx);
	if (v != NULL) {
		*len = v->len < size ? v->len : size;
		memcpy(out, v->d, *len);
		found = true;
	}
	pthread_mutex_unlock(&f->lock);
	return found;
}

bool fakerig_memory(struct fakerig *f, int channel, uint64_t *hz, char *name, size_t size)
{
	bool used = false;

	if (channel < 1 || channel > C_MEMORIES)
		return false;
	pthread_mutex_lock(&f->lock);
	if (f->mem[channel].used) {
		used = true;
		*hz = f->mem[channel].freq;
		snprintf(name, size, "%s", f->mem[channel].name);
	}
	pthread_mutex_unlock(&f->lock);
	return used;
}

bool fakerig_fixed_edge(struct fakerig *f, int range, int edge, uint64_t *low, uint64_t *high)
{
	bool ok = false;

	if (range < 1 || range > C_EDGE_RANGES || edge < 1 || edge > 4)
		return false;
	pthread_mutex_lock(&f->lock);
	if (f->edge[range - 1][edge - 1].high != 0) {
		*low = f->edge[range - 1][edge - 1].low;
		*high = f->edge[range - 1][edge - 1].high;
		ok = true;
	}
	pthread_mutex_unlock(&f->lock);
	return ok;
}

void fakerig_set_value(struct fakerig *f, const char *type, int rx, const uint8_t *d, size_t len)
{
	int cmd = -1;

	pthread_mutex_lock(&f->lock);
	for (size_t i = 0; i < f->def.n_cmds; i++) {
		if (strcmp(f->def.cmds[i].type, type) == 0) {
			cmd = (int)i;
			break;
		}
	}
	if (cmd >= 0)
		value_store(f, cmd, rx, d, len);
	pthread_mutex_unlock(&f->lock);
}

void fakerig_set_dual_watch(struct fakerig *f, bool on)
{
	pthread_mutex_lock(&f->lock);
	f->dual_watch = on;
	if (!on && group_rig(f))
		f->selected = 0;	/* MAIN alone */
	pthread_mutex_unlock(&f->lock);
}

size_t fakerig_civ_exchange(struct fakerig *f, const uint8_t *in, size_t n, uint8_t *out, size_t max)
{
	size_t got;

	pthread_mutex_lock(&f->lock);
	f->cap = out;
	f->cap_max = max;
	f->cap_n = 0;
	handle_civ_data(f, in, n);
	got = f->cap_n;
	f->cap = NULL;
	pthread_mutex_unlock(&f->lock);
	return got;
}

void fakerig_set_gateway(struct fakerig *f, int mode)
{
	pthread_mutex_lock(&f->lock);
	if (f->gateway != mode)
		say(f, "DV gateway %s", mode == 2 ? "access point mode" : mode == 1 ? "terminal mode" : "off");
	f->gateway = mode >= 0 && mode <= 2 ? mode : 0;
	pthread_mutex_unlock(&f->lock);
}



// The 44-byte header of a 16-bit mono PCM WAV of bytes at rate
static void wav_header(FILE *fp, uint32_t rate, uint32_t bytes)
{
	uint8_t h[44];
	const uint32_t riff = bytes + 36;
	const uint32_t brate = rate * 2;

	memcpy(h, "RIFF", 4);
	memcpy(h + 8, "WAVEfmt ", 8);
	memcpy(h + 36, "data", 4);
	for (int i = 0; i < 4; i++) {
		h[4 + i] = (uint8_t)(riff >> (8 * i));
		h[24 + i] = (uint8_t)(rate >> (8 * i));
		h[28 + i] = (uint8_t)(brate >> (8 * i));
		h[40 + i] = (uint8_t)(bytes >> (8 * i));
	}
	h[16] = 16;
	h[17] = h[18] = h[19] = 0;
	h[20] = 1;
	h[21] = 0;
	h[22] = 1;
	h[23] = 0;
	h[32] = 2;
	h[33] = 0;
	h[34] = 16;
	h[35] = 0;
	fseek(fp, 0, SEEK_SET);
	fwrite(h, 1, sizeof(h), fp);
	fseek(fp, 0, SEEK_END);
}

// The TX audio recorded to a WAV (2026-12-24, wfba2's RADE transmit checked): path starts
// it, NULL ends it (the header then written); 16-bit mono PCM (TX codec 0x04) as sent
int fakerig_tx_record(struct fakerig *f, const char *path)
{
	int rc = 0;

	pthread_mutex_lock(&f->lock);
	if (f->txrec != NULL) {
		wav_header(f->txrec, f->tx_rate != 0 ? f->tx_rate : 48000, f->txrec_bytes);
		fclose(f->txrec);
		say(f, "TX audio recorded: %u bytes at %u Hz (codec 0x%02x)", (unsigned int)f->txrec_bytes,
			(unsigned int)f->tx_rate, f->tx_codec);
		f->txrec = NULL;
	}
	if (path != NULL) {
		f->txrec = fopen(path, "wb");
		f->txrec_bytes = 0;
		if (f->txrec != NULL)
			wav_header(f->txrec, 48000, 0);
		else
			rc = -1;
	}
	pthread_mutex_unlock(&f->lock);
	return rc;
}
// A 16-bit mono PCM WAV played once as a receiver's audio (2026-12-24, wfba2's FreeDV
// receiver against RADE modem audio); 0, or -1 when the file is not one
int fakerig_play_wav(struct fakerig *f, int receiver, const char *path)
{
	FILE *fp = fopen(path, "rb");
	uint8_t h[12];
	uint32_t rate = 0;
	uint16_t channels = 0;
	uint16_t bits = 0;
	int16_t *data = NULL;
	size_t n = 0;

	if (fp == NULL || receiver < 0 || receiver > 1)
		goto fail;
	if (fread(h, 1, 12, fp) != 12 || memcmp(h, "RIFF", 4) != 0 || memcmp(h + 8, "WAVE", 4) != 0)
		goto fail;
	for (;;) {
		uint8_t c[8];
		uint32_t len;

		if (fread(c, 1, 8, fp) != 8)
			goto fail;
		len = (uint32_t)c[4] | (uint32_t)c[5] << 8 | (uint32_t)c[6] << 16 | (uint32_t)c[7] << 24;
		if (memcmp(c, "fmt ", 4) == 0 && len >= 16) {
			uint8_t fmt[16];

			if (fread(fmt, 1, 16, fp) != 16 || fseek(fp, (long)(len - 16), SEEK_CUR) != 0)
				goto fail;
			channels = (uint16_t)(fmt[2] | fmt[3] << 8);
			rate = (uint32_t)fmt[4] | (uint32_t)fmt[5] << 8 | (uint32_t)fmt[6] << 16 | (uint32_t)fmt[7] << 24;
			bits = (uint16_t)(fmt[14] | fmt[15] << 8);
		} else if (memcmp(c, "data", 4) == 0) {
			if (channels != 1 || bits != 16 || rate == 0 || len < 4)
				goto fail;
			n = len / 2;
			data = malloc(n * sizeof(*data));
			if (data == NULL || fread(data, sizeof(*data), n, fp) != n)
				goto fail;
			break;
		} else if (fseek(fp, (long)len, SEEK_CUR) != 0) {
			goto fail;
		}
	}
	fclose(fp);
	pthread_mutex_lock(&f->lock);
	free(f->wav);
	f->wav = data;
	f->wav_n = n;
	f->wav_rate = rate;
	f->wav_from = f->audio_pos;
	f->wav_rx = receiver;
	say(f, "playing %s on %s: %.1f s at %u Hz", path, receiver == 0 ? "MAIN" : "SUB", (double)n / rate,
		(unsigned int)rate);
	pthread_mutex_unlock(&f->lock);
	return 0;
fail:
	if (fp != NULL)
		fclose(fp);
	free(data);
	return -1;
}
void fakerig_set_dv_heard(struct fakerig *f, const char *calls, const char *msg, bool busy)
{
	snprintf(f->dvrx_call, sizeof(f->dvrx_call), "%s", calls);
	snprintf(f->dvrx_msg, sizeof(f->dvrx_msg), "%s", msg);
	f->dvrx_busy = busy;
	say(f, "DV heard \"%s\" \"%s\"%s", f->dvrx_call, f->dvrx_msg, busy ? " (receiving)" : "");
}
