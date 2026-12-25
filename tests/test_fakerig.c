// SPDX-License-Identifier: GPL-3.0-or-later
//
// End to end: wfba2's link layer and the libx6100_app core against fakerig as an
// IC-785x on loopback. Login, rig identification, both receivers' frequency and
// mode, a frequency set from the client, a change on the rig (transceive), SUB
// selected (MAIN / SUB mapping), scope rows, RX audio, a refused login.
//

#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "app/conns.h"
#include "app/link.h"
#include "fakerig/fakerig.h"

#define C_RIG_DIR	"third_party/libx6100_app/rigs"

static int G_FAILS;

#define CHECK(cond) do { \
	if (!(cond)) { \
		fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
		G_FAILS++; \
	} \
} while (0)

//
// fakerig in its own thread
//

struct rig_thread {
	struct fakerig *f;
	pthread_t t;
	atomic_int stop;
};

static void *rig_main(void *arg)
{
	struct rig_thread *r = arg;

	while (!atomic_load(&r->stop))
		fakerig_step(r->f, 5);
	return NULL;
}

static int rig_start_file(struct rig_thread *r, const char *user, const char *pass, const char *path)
{
	struct fakerig_opts o;
	char err[256];

	memset(r, 0, sizeof(*r));
	memset(&o, 0, sizeof(o));
	o.rig_path = path;
	o.port = 0;	/* any free ports */
	o.trace = getenv("FAKERIG_TRACE") != NULL;
	o.user = user;
	o.pass = pass;
	if (fakerig_open(&r->f, &o, err, sizeof(err)) != 0) {
		fprintf(stderr, "fakerig: %s\n", err);
		return -1;
	}
	return pthread_create(&r->t, NULL, rig_main, r);
}

static int rig_start(struct rig_thread *r, const char *user, const char *pass)
{
	return rig_start_file(r, user, pass, C_RIG_DIR "/IC-785x.rig");
}

static void rig_stop(struct rig_thread *r)
{
	atomic_store(&r->stop, 1);
	pthread_join(r->t, NULL);
	fakerig_close(r->f);
}

//
// Waiting for a condition on the link view, polled every 20 ms
//

static double secs_since(const struct timespec *t0)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return (double)(t.tv_sec - t0->tv_sec) + (double)(t.tv_nsec - t0->tv_nsec) / 1e9;
}

static void sleep_ms(long ms)
{
	struct timespec ts = { ms / 1000, (ms % 1000) * 1000000L };

	nanosleep(&ts, NULL);
}

typedef bool (*view_pred)(const struct link_view *v, const void *arg);

static bool wait_view(view_pred pred, const void *arg, double timeout_s, struct link_view *out)
{
	struct timespec t0;

	clock_gettime(CLOCK_MONOTONIC, &t0);
	while (secs_since(&t0) < timeout_s) {
		link_poll(out);
		if (pred(out, arg))
			return true;
		sleep_ms(20);
	}
	return false;
}

//
// Waiting for a condition on the rig's own state
//

typedef bool (*rig_pred)(const struct fakerig_stats *st, const void *arg);

static bool wait_rig(struct rig_thread *r, rig_pred pred, const void *arg, double timeout_s, struct fakerig_stats *out)
{
	struct link_view v;
	struct timespec t0;

	clock_gettime(CLOCK_MONOTONIC, &t0);
	while (secs_since(&t0) < timeout_s) {
		link_poll(&v);	/* as the app every frame: what waits on an answer goes on */
		fakerig_get_stats(r->f, out);
		if (pred(out, arg))
			return true;
		sleep_ms(10);
	}
	return false;
}

static bool p_rig_main_freq(const struct fakerig_stats *st, const void *arg)
{
	return st->freq_hz[0] == *(const uint64_t *)arg;
}

static bool p_rig_sub_freq(const struct fakerig_stats *st, const void *arg)
{
	return st->freq_hz[1] == *(const uint64_t *)arg;
}

static bool p_sub_freq(const struct link_view *v, const void *arg)
{
	const int i = link_rx_index(&v->radio, 1);

	return v->radio.rx[i].freq_valid[0] && v->radio.rx[i].freq_hz[0] == *(const uint64_t *)arg;
}

static bool p_rig_sub_selected(const struct fakerig_stats *st, const void *arg)
{
	(void)arg;
	return st->selected == 1;
}

static bool p_rig_standby(const struct fakerig_stats *st, const void *arg)
{
	(void)arg;
	return st->standby;
}

static bool p_rig_awake(const struct fakerig_stats *st, const void *arg)
{
	(void)arg;
	return !st->standby;
}

// Connected, the rig not answering (in standby): no rig file
static bool p_rig_gone(const struct link_view *v, const void *arg)
{
	(void)arg;
	return v->connected && !v->radio.rig_valid;
}

static bool p_ready(const struct link_view *v, const void *arg)
{
	(void)arg;
	return v->connected && v->radio.rig_valid && v->radio.rx[0].freq_valid[0] && v->radio.rx[1].freq_valid[0] &&
		v->radio.rx[0].mode[0].valid;
}

static bool p_main_freq(const struct link_view *v, const void *arg)
{
	const uint64_t want = *(const uint64_t *)arg;
	const int i = link_rx_index(&v->radio, 0);

	return v->radio.rx[i].freq_valid[0] && v->radio.rx[i].freq_hz[0] == want;
}

static bool p_sub_selected(const struct link_view *v, const void *arg)
{
	(void)arg;
	return v->radio.rx_selected.valid && v->radio.rx_selected.value == 1 &&
		v->radio.rx[0].freq_hz[0] == 14100000 && v->radio.rx[1].freq_hz[0] == 7074000;	/* MAIN / SUB (addition 34) */
}

static bool p_main_selected(const struct link_view *v, const void *arg)
{
	(void)arg;
	return v->radio.rx_selected.valid && v->radio.rx_selected.value == 0 &&
		v->radio.rx[0].freq_hz[0] == 14100000 && v->radio.rx[1].freq_hz[0] == 7074000;
}

static bool p_ended(const struct link_view *v, const void *arg)
{
	(void)arg;
	return v->state == SESSION_FAILED || v->state == SESSION_LOST;
}

//
// Scope predicates: arg is the wanted value
//

static bool p_rig_scope_single(const struct fakerig_stats *st, const void *arg)
{
	return !st->scope_dual && st->scope_rx == *(const int *)arg;
}

static bool p_rig_scope_dual(const struct fakerig_stats *st, const void *arg)
{
	(void)arg;
	return st->scope_dual;
}

static bool p_rig_sub_ref(const struct fakerig_stats *st, const void *arg)
{
	return st->scope_ref[1] == *(const int *)arg;
}

static bool p_rig_main_hold(const struct fakerig_stats *st, const void *arg)
{
	return st->scope_hold[0] == *(const bool *)arg;
}

// A row of each receiver newer than the sequence numbers in arg (uint32_t[2])
static bool p_rows_both(const struct link_view *v, const void *arg)
{
	const uint32_t *seq = arg;
	struct radio_scope_row row;

	(void)v;
	for (int rx = 0; rx < 2; rx++) {
		if (!link_scope_row(rx, &row) || row.seq <= seq[rx])
			return false;
	}
	return true;
}

// MAIN rows span the wanted width in Hz (arg)
static bool p_main_row_width(const struct link_view *v, const void *arg)
{
	struct radio_scope_row row;

	(void)v;
	return link_scope_row(0, &row) && row.high_hz - row.low_hz == *(const uint64_t *)arg;
}

static bool p_main_span(const struct link_view *v, const void *arg)
{
	return v->radio.rx[0].scope.span_hz.valid && v->radio.rx[0].scope.span_hz.value == *(const int *)arg;
}

//
// A stored rig value: arg is a struct want_value
//

struct want_value {
	const char *type;
	int rx;
	uint8_t d[8];
	size_t len;
};

static struct rig_thread *G_RIG_FOR_VALUES;

static bool p_rig_value(const struct fakerig_stats *st, const void *arg)
{
	const struct want_value *w = arg;
	uint8_t d[16];
	size_t len = 0;

	(void)st;
	return fakerig_value(G_RIG_FOR_VALUES->f, w->type, w->rx, d, sizeof(d), &len) && len == w->len &&
		memcmp(d, w->d, len) == 0;
}

static bool p_sub_af(const struct link_view *v, const void *arg)
{
	return v->radio.rx[1].af_gain.valid && v->radio.rx[1].af_gain.value == *(const int *)arg;
}

static bool p_rig_sub_mode(const struct fakerig_stats *st, const void *arg)
{
	return st->mode_reg[1] == *(const int *)arg;
}

// The rig's scope Averaging in the view (arg: int)
static bool p_scope_avg(const struct link_view *v, const void *arg)
{
	return v->radio.scope_avg.valid && v->radio.scope_avg.value == *(const int *)arg;
}

static bool p_rig_main_mode(const struct fakerig_stats *st, const void *arg)
{
	return st->mode_reg[0] == *(const int *)arg;
}

// MAIN's mode register in the view (arg: int)
static bool p_main_mode(const struct link_view *v, const void *arg)
{
	const int i = link_rx_index(&v->radio, 0);

	return v->radio.rx[i].mode[0].valid && v->radio.rx[i].mode[0].reg == *(const int *)arg;
}

// The selected receiver only (arg: int, 0 MAIN / 1 SUB)
static bool p_selected_is(const struct link_view *v, const void *arg)
{
	return v->radio.rx_selected.valid && v->radio.rx_selected.value == *(const int *)arg;
}

static bool p_rig_tx(const struct fakerig_stats *st, const void *arg)
{
	return st->transmit == *(const bool *)arg;
}

static bool p_rig_tx_audio(const struct fakerig_stats *st, const void *arg)
{
	return st->audio_bytes_in > *(const uint32_t *)arg;
}

static bool p_view_ptt(const struct link_view *v, const void *arg)
{
	return v->ptt == *(const bool *)arg;
}

static bool p_tx_ready(const struct link_view *v, const void *arg)
{
	(void)arg;
	return v->tx_available;
}

// A memory channel as the link last read it: arg is a struct want_mem
struct want_mem {
	int channel;
	bool empty;
	uint64_t hz;
	const char *name;
};

static bool p_link_memory(const struct link_view *v, const void *arg)
{
	const struct want_mem *w = arg;
	struct radio_memory m;

	(void)v;
	if (!link_memory_get(w->channel, &m) || m.empty != w->empty)
		return false;
	return w->empty || (m.freq_hz == w->hz && strcmp(m.name, w->name) == 0);
}

static bool p_rig_memory(const struct fakerig_stats *st, const void *arg)
{
	const struct want_mem *w = arg;
	uint64_t hz = 0;
	char name[16];

	(void)st;
	if (!fakerig_memory(G_RIG_FOR_VALUES->f, w->channel, &hz, name, sizeof(name)))
		return w->empty;
	return !w->empty && hz == w->hz;
}

// A fixed edge as the link last read it, and on the rig: arg is a struct want_edge
struct want_edge {
	int range;
	int edge;
	uint64_t low;
	uint64_t high;
};

static bool p_link_edge(const struct link_view *v, const void *arg)
{
	const struct want_edge *w = arg;
	struct radio_scope_edge e;

	(void)v;
	return link_fixed_edge_get(w->range, w->edge, &e) && e.low_hz == w->low && e.high_hz == w->high;
}

static bool p_rig_edge(const struct fakerig_stats *st, const void *arg)
{
	const struct want_edge *w = arg;
	uint64_t low = 0;
	uint64_t high = 0;

	(void)st;
	return fakerig_fixed_edge(G_RIG_FOR_VALUES->f, w->range, w->edge, &low, &high) && low == w->low &&
		high == w->high;
}

// MAIN's scope rows between two edges: arg is a struct want_edge (range, edge unused)
static bool p_main_row_edges(const struct link_view *v, const void *arg)
{
	const struct want_edge *w = arg;
	struct radio_scope_row row;

	(void)v;
	return link_scope_row(0, &row) && row.low_hz == w->low && row.high_hz == w->high;
}

static struct conn rig_conn(const struct rig_thread *r, const char *user, const char *pass)
{
	struct conn c;

	conn_defaults(&c);
	snprintf(c.label, sizeof(c.label), "%s", "fake 785x");
	snprintf(c.host, sizeof(c.host), "%s", "127.0.0.1");
	c.port = fakerig_port(r->f, 0);
	snprintf(c.user, sizeof(c.user), "%s", user);
	snprintf(c.pass, sizeof(c.pass), "%s", pass);
	return c;
}

//
// The session
//

static void test_session(void)
{
	struct rig_thread r;
	struct conn c;
	struct link_view v;
	struct fakerig_stats st;
	struct radio_scope_row row;
	uint64_t want;
	bool have_row = false;
	struct timespec t0;

	if (rig_start(&r, NULL, NULL) != 0) {
		G_FAILS++;
		return;
	}
	CHECK(strcmp(fakerig_model(r.f), "IC-785x") == 0);
	c = rig_conn(&r, "any", "thing");
	CHECK(link_open(&c, C_RIG_DIR, true) == 0);

	//
	// Connected, rig identified, both receivers read
	//
	CHECK(wait_view(p_ready, NULL, 10.0, &v));
	CHECK(strcmp(v.radio.model, "IC-785x") == 0);
	CHECK(v.radio.receivers == 2);
	CHECK(!v.radio.rx_selected.valid || v.radio.rx_selected.value == 0);
	CHECK(link_rx_index(&v.radio, 0) == 0 && link_rx_index(&v.radio, 1) == 1);
	CHECK(v.radio.rx[0].freq_hz[0] == 14074000);
	CHECK(v.radio.rx[1].freq_hz[0] == 7074000);
	CHECK(strcmp(v.radio.rx[0].mode[0].name, "USB") == 0);

	//
	// A frequency from the client reaches the rig and comes back
	//
	// The core shows a set at once (before it is sent): wait for the rig as well
	want = 14075500;
	CHECK(session_set_freq(link_session(), 0, want) == 0);
	CHECK(wait_rig(&r, p_rig_main_freq, &want, 5.0, &st));
	CHECK(wait_view(p_main_freq, &want, 5.0, &v));

	//
	// The rig's own knob (CI-V transceive)
	//
	want = 14100000;
	fakerig_set_freq(r.f, 0, want);
	CHECK(wait_view(p_main_freq, &want, 5.0, &v));

	//
	// SUB selected: on a Command29 rig rx[0] / rx[1] stay MAIN / SUB (core addition 34;
	// a real IC-7851 showed them swapped when they were taken for selected / other)
	//
	CHECK(session_set_value(link_session(), "VFO Main/Sub Band", 0, 1) == 0);
	CHECK(wait_rig(&r, p_rig_sub_selected, NULL, 5.0, &st));
	CHECK(wait_view(p_sub_selected, NULL, 5.0, &v));
	CHECK(v.radio.rx_absolute && link_rx_index(&v.radio, 0) == 0 && link_rx_index(&v.radio, 1) == 1);
	CHECK(v.radio.rx[link_rx_index(&v.radio, 0)].freq_hz[0] == 14100000);
	CHECK(v.radio.rx[link_rx_index(&v.radio, 1)].freq_hz[0] == 7074000);
	fakerig_get_stats(r.f, &st);
	CHECK(st.selected == 1);

	//
	// MAIN pressed on the rig itself (nothing sent): the core's poll of the selected
	// receiver (libx6100_app addition 8) picks it up, MAIN stays on MAIN
	//
	fakerig_select(r.f, 0);
	CHECK(wait_view(p_main_selected, NULL, 5.0, &v));
	CHECK(link_rx_index(&v.radio, 0) == 0);
	CHECK(v.radio.rx[link_rx_index(&v.radio, 0)].freq_hz[0] == 14100000);
	CHECK(v.radio.rx[link_rx_index(&v.radio, 1)].freq_hz[0] == 7074000);

	//
	// Scope rows and RX audio flow
	//
	// No scope window open (core addition 94, 2026-12-25): no scope data from the rig; one
	// opened: the rows come
	fakerig_get_stats(r.f, &st);
	{
		const uint32_t early = st.scope_rows_sent;	/* one may go out before the rig has the command */

		sleep_ms(400);
		fakerig_get_stats(r.f, &st);
		CHECK(st.scope_rows_sent == early);
	}
	link_scope_windows(true, false);
	link_poll(&v);
	clock_gettime(CLOCK_MONOTONIC, &t0);
	while (!have_row && secs_since(&t0) < 5.0) {
		have_row = session_get_scope_row(link_session(), 0, &row) ||
			session_get_scope_row(link_session(), 1, &row);
		sleep_ms(20);
	}
	CHECK(have_row);
	if (have_row) {
		CHECK(row.len == 689);
		CHECK(row.high_hz > row.low_hz);
	}
	fakerig_get_stats(r.f, &st);
	CHECK(st.scope_rows_sent > 0);
	CHECK(st.audio_packets_sent > 0);
	CHECK(st.civ_unknown == 0);

	//
	// RX audio arrives and is decoded (SDL dummy output)
	//
	{
		struct session_info info;

		session_get_info(link_session(), &info);
		CHECK(info.audio_packets > 0);
		CHECK(info.audio_decode_errors == 0);
	}

	//
	// SUB tuned by steps (100 Hz) and set directly while MAIN is selected
	// (libx6100_app addition 9); MAIN does not move
	//
	CHECK(link_get_step(0) == 100 && link_get_step(1) == 100);
	CHECK(link_tune(1, 5) == 0);
	want = 7074500;
	CHECK(wait_rig(&r, p_rig_sub_freq, &want, 5.0, &st));
	CHECK(st.freq_hz[0] == 14100000);
	want = 7080000;
	CHECK(link_set_freq(1, want) == 0);
	CHECK(wait_rig(&r, p_rig_sub_freq, &want, 5.0, &st));
	CHECK(wait_view(p_sub_freq, &want, 5.0, &v));

	//
	// MAIN tuned with a 1 kHz step
	//
	link_set_step(0, 1000);
	CHECK(link_tune(0, -2) == 0);
	want = 14098000;
	CHECK(wait_rig(&r, p_rig_main_freq, &want, 5.0, &st));

	// The steps are per receiver: SUB keeps its 100 Hz, MAIN its 1 kHz after it
	CHECK(link_get_step(1) == 100);
	CHECK(link_tune(1, 3) == 0);
	want = 7080300;
	CHECK(wait_rig(&r, p_rig_sub_freq, &want, 5.0, &st));
	CHECK(st.freq_hz[0] == 14098000);
	CHECK(link_tune(0, 1) == 0);
	want = 14099000;
	CHECK(wait_rig(&r, p_rig_main_freq, &want, 5.0, &st));
	link_set_step(0, 100);

	//
	// Scope windows: one gives a single scope on that receiver, both the dual
	// scope with rows of both receivers (applied by link_poll)
	//
	{
		const int want_main = 0;
		const int want_sub = 1;
		const int want_ref = -125;
		const bool hold_on = true;
		const bool hold_off = false;
		uint32_t seq[2] = { 0, 0 };
		const int want_span = 50000;
		uint64_t width;
		struct radio_scope_row srow;
		uint32_t rows;

		// Closed: the rows stop; opened again below: they come back
		link_scope_windows(false, false);
		sleep_ms(400);
		fakerig_get_stats(r.f, &st);
		rows = st.scope_rows_sent;
		CHECK(rows > 0);
		sleep_ms(500);
		fakerig_get_stats(r.f, &st);
		CHECK(st.scope_rows_sent == rows);

		link_scope_windows(false, true);
		link_poll(&v);
		CHECK(wait_rig(&r, p_rig_scope_single, &want_sub, 5.0, &st));
		link_scope_windows(true, false);
		link_poll(&v);
		CHECK(wait_rig(&r, p_rig_scope_single, &want_main, 5.0, &st));
		link_scope_windows(true, true);
		link_poll(&v);
		CHECK(wait_rig(&r, p_rig_scope_dual, NULL, 5.0, &st));
		for (int rx = 0; rx < 2; rx++) {
			if (link_scope_row(rx, &srow))
				seq[rx] = srow.seq;
		}
		CHECK(wait_view(p_rows_both, seq, 5.0, &v));

		//
		// REF -12.5 dB on SUB, HOLD on MAIN, MAIN one span wider (+-25k to +-50k)
		//
		CHECK(link_scope_set(1, "Scope Ref", want_ref) == 0);
		CHECK(wait_rig(&r, p_rig_sub_ref, &want_ref, 5.0, &st));
		CHECK(link_scope_set(0, "Scope Hold", 1) == 0);
		CHECK(wait_rig(&r, p_rig_main_hold, &hold_on, 5.0, &st));
		CHECK(link_scope_set(0, "Scope Hold", 0) == 0);
		CHECK(wait_rig(&r, p_rig_main_hold, &hold_off, 5.0, &st));
		CHECK(v.radio.rx[0].scope.span_hz.valid && v.radio.rx[0].scope.span_hz.value == 25000);
		CHECK(link_scope_span(0, 1) == 0);
		width = 100000;
		CHECK(wait_view(p_main_row_width, &width, 5.0, &v));
		CHECK(wait_view(p_main_span, &want_span, 5.0, &v));
		CHECK(link_scope_span(0, -1) == 0);
		width = 50000;
		CHECK(wait_view(p_main_row_width, &width, 5.0, &v));
		fakerig_get_stats(r.f, &st);
		CHECK(st.civ_unknown == 0);
	}

	//
	// Controls (phase 4): switches and cycles per receiver with the Command29 prefix,
	// a slider read back into that receiver's value, a mode key, BAND keys with
	// their memory, CHANGE, RIT in Hz
	//
	{
		const struct want_value nb_sub = { "Noise Blanker", 1, { 0x01 }, 1 };
		const struct want_value att_main = { "Attenuator Status", 0, { 0x06 }, 1 };
		const struct want_value af_sub = { "AF Gain", 1, { 0x02, 0x00 }, 2 };
		const struct want_value tpf_sub = { "Twin Peak Filter", 1, { 0x01 }, 1 };
		const struct want_value rit = { "RIT Frequency", -1, { 0x50, 0x12, 0x01 }, 3 };
		const int af = 200;
		const int cw = 3;

		G_RIG_FOR_VALUES = &r;
		link_poll(&v);
		CHECK(link_control_press(CTL_NB, 1) == 0);
		CHECK(wait_rig(&r, p_rig_value, &nb_sub, 5.0, &st));
		CHECK(link_control_press(CTL_ATT, 0) == 0);
		CHECK(wait_rig(&r, p_rig_value, &att_main, 5.0, &st));
		CHECK(link_control_set(CTL_AF, 1, af) == 0);
		CHECK(wait_rig(&r, p_rig_value, &af_sub, 5.0, &st));
		CHECK(wait_view(p_sub_af, &af, 5.0, &v));
		CHECK(link_control_press(CTL_TPF, 1) == 0);
		CHECK(wait_rig(&r, p_rig_value, &tpf_sub, 5.0, &st));
		CHECK(link_control_set(CTL_RIT_HZ, 0, -1250) == 0);
		CHECK(wait_rig(&r, p_rig_value, &rit, 5.0, &st));

		// P.AMP of MAIN, then SUB selected and P.AMP pressed for SUB: SUB's own preamp
		// steps from OFF (not on from MAIN's)
		{
			const struct want_value pre_main = { "Preamp Status", 0, { 0x01 }, 1 };
			const struct want_value pre_sub = { "Preamp Status", 1, { 0x01 }, 1 };

			CHECK(link_control_press(CTL_PREAMP, 0) == 0);
			CHECK(wait_rig(&r, p_rig_value, &pre_main, 5.0, &st));
			CHECK(link_control_set(CTL_SELECT, 0, 1) == 0);
			CHECK(wait_rig(&r, p_rig_sub_selected, NULL, 5.0, &st));
			CHECK(wait_view(p_selected_is, &(const int){ 1 }, 5.0, &v));
			CHECK(link_control_press(CTL_PREAMP, 1) == 0);
			CHECK(wait_rig(&r, p_rig_value, &pre_sub, 5.0, &st));
			if (!p_rig_value(&st, &pre_sub)) {
				uint8_t d[8];
				size_t n = 0;

				fakerig_value(r.f, "Preamp Status", 1, d, sizeof(d), &n);
				fprintf(stderr, "SUB preamp on the rig: %zu bytes, %02x; in the view %d/%d\n", n, n > 0 ? d[0] : 0,
					v.radio.rx[1].preamp.valid, v.radio.rx[1].preamp.value);
			}
			CHECK(link_control_set(CTL_SELECT, 0, 0) == 0);
			CHECK(wait_view(p_selected_is, &(const int){ 0 }, 5.0, &v));
		}

		// VSC (core addition 40, 16 4C in the 785x file): MAIN's on, SUB's stays off
		{
			const struct want_value vsc_main = { "VSC Status", 0, { 0x01 }, 1 };
			const struct want_value vsc_sub = { "VSC Status", 1, { 0x01 }, 1 };

			CHECK(link_has(CTL_VSC));
			CHECK(link_control_press(CTL_VSC, 0) == 0);
			CHECK(wait_rig(&r, p_rig_value, &vsc_main, 5.0, &st));
			CHECK(!p_rig_value(&st, &vsc_sub));
		}

		// The rig's scope Averaging (core addition 41, 1A 05 0187 on the 785x): set
		// there, back in the view
		{
			const struct want_value avg3 = { "Scope Averaging", -1, { 0x02 }, 1 };	/* one for the rig */

			CHECK(link_has_command("Scope Averaging"));
			CHECK(link_scope_set(0, "Scope Averaging", 2) == 0);
			CHECK(wait_rig(&r, p_rig_value, &avg3, 5.0, &st));
			CHECK(wait_view(p_scope_avg, &(const int){ 2 }, 5.0, &v));
		}

		CHECK(link_mode_key(1, "CW") == 0);
		CHECK(wait_rig(&r, p_rig_sub_mode, &cw, 5.0, &st));

		// MAIN to 7 MHz and back, by the rig's band stacking registers (addition 39). 7 MHz
		// never left: its register holds the band's start in LSB. 14 MHz returns where it
		// was, in its mode; 7 MHz again where MAIN left it, in RTTY
		{
			const uint64_t start40 = 7000000;
			const uint64_t rtty40 = 7040000;
			const int lsb = 0;
			const int rtty = 4;
			int want_mode;

			fakerig_get_stats(r.f, &st);
			want = st.freq_hz[0];
			want_mode = st.mode_reg[0];
			CHECK(want_mode != lsb && want_mode != rtty);
			CHECK(link_band_key(0, "7") == 0);
			CHECK(wait_rig(&r, p_rig_main_freq, &start40, 5.0, &st));
			CHECK(wait_rig(&r, p_rig_main_mode, &lsb, 5.0, &st));
			CHECK(wait_view(p_main_freq, &start40, 5.0, &v));
			CHECK(link_set_freq(0, rtty40) == 0);
			CHECK(link_mode_key(0, "RTTY") == 0);
			CHECK(wait_rig(&r, p_rig_main_mode, &rtty, 5.0, &st));
			CHECK(wait_view(p_main_freq, &rtty40, 5.0, &v));
			CHECK(wait_view(p_main_mode, &rtty, 5.0, &v));
			CHECK(link_band_key(0, "14") == 0);
			CHECK(wait_rig(&r, p_rig_main_freq, &want, 5.0, &st));
			CHECK(wait_rig(&r, p_rig_main_mode, &want_mode, 5.0, &st));
			CHECK(wait_view(p_main_freq, &want, 5.0, &v));
			CHECK(wait_view(p_main_mode, &want_mode, 5.0, &v));
			CHECK(link_band_key(0, "7") == 0);
			CHECK(wait_rig(&r, p_rig_main_freq, &rtty40, 5.0, &st));
			CHECK(wait_rig(&r, p_rig_main_mode, &rtty, 5.0, &st));
			CHECK(wait_view(p_main_freq, &rtty40, 5.0, &v));
			CHECK(link_band_key(0, "14") == 0);
			CHECK(wait_rig(&r, p_rig_main_freq, &want, 5.0, &st));
		}

		// CHANGE: MAIN and SUB trade frequencies
		{
			const uint64_t sub_was = st.freq_hz[1];

			CHECK(link_command("VFO Swap M/S") == 0);
			CHECK(wait_rig(&r, p_rig_main_freq, &sub_was, 5.0, &st));
			CHECK(st.freq_hz[1] == want);
		}
		fakerig_get_stats(r.f, &st);
		CHECK(st.civ_unknown == 0);
	}

	//
	// TX (phase 5): PTT with the test tone keys the rig and TX audio arrives; PTT
	// off unkeys it. Keyed and no longer polled: the heartbeat lapses and the core
	// releases PTT on the rig
	//
	{
		const bool on = true;
		const bool off = false;
		uint32_t bytes;

		CHECK(wait_view(p_tx_ready, NULL, 5.0, &v));
		CHECK(v.capture);
		link_set_test_tone(true);
		fakerig_get_stats(r.f, &st);
		bytes = st.audio_bytes_in;
		CHECK(link_ptt(true) == 0);
		CHECK(wait_rig(&r, p_rig_tx, &on, 5.0, &st));
		CHECK(wait_view(p_view_ptt, &on, 5.0, &v));
		CHECK(wait_rig(&r, p_rig_tx_audio, &bytes, 5.0, &st));
		CHECK(link_ptt(false) == 0);
		CHECK(wait_rig(&r, p_rig_tx, &off, 5.0, &st));
		CHECK(wait_view(p_view_ptt, &off, 5.0, &v));

		CHECK(link_ptt_toggle() == 0);
		CHECK(wait_rig(&r, p_rig_tx, &on, 5.0, &st));
		sleep_ms(2500);		/* no link_poll: no heartbeat */
		fakerig_get_stats(r.f, &st);
		CHECK(!st.transmit);
		link_poll(&v);
		CHECK(!v.ptt);
		link_set_test_tone(false);
	}

	//
	// Set Mode levels: SUB's NR level with the receiver prefix, the rig's VOX gain,
	// MAIN's filter shape to SOFT
	//
	{
		const struct want_value nr_sub = { "NR Level", 1, { 0x02, 0x00 }, 2 };
		const struct want_value vox = { "Vox Gain", -1, { 0x01, 0x00 }, 2 };
		const struct want_value soft = { "Filter Shape", 0, { 0x01 }, 1 };

		CHECK(link_control_set(CTL_NR_LEVEL, 1, 200) == 0);
		CHECK(wait_rig(&r, p_rig_value, &nr_sub, 5.0, &st));
		CHECK(link_control_set(CTL_VOX_GAIN, 0, 100) == 0);
		CHECK(wait_rig(&r, p_rig_value, &vox, 5.0, &st));
		CHECK(link_control_press(CTL_FILTER_SHAPE, 0) == 0);
		CHECK(wait_rig(&r, p_rig_value, &soft, 5.0, &st));
	}

	//
	// CW keyer and voice memories (phase 6): a 37 character text goes out as a 30
	// character frame and the rest (the rig holds the last), STOP, T3
	//
	{
		const struct want_value cw_rest = { "Send CW", -1, { 'D', 'E', ' ', 'T', 'E', 'S', 'T' }, 7 };
		const struct want_value cw_stop = { "Send CW", -1, { 0xff }, 1 };
		const struct want_value t3 = { "Voice TX Memory", -1, { 0x03 }, 1 };

		CHECK(link_send_cw("cq cq cq cq cq cq cq cq cq cq de test") == 0);
		CHECK(wait_rig(&r, p_rig_value, &cw_rest, 5.0, &st));
		CHECK(link_stop_cw() == 0);
		CHECK(wait_rig(&r, p_rig_value, &cw_stop, 5.0, &st));
		CHECK(link_voice(3) == 0);
		CHECK(wait_rig(&r, p_rig_value, &t3, 5.0, &st));
		CHECK(link_voice(9) != 0);
		fakerig_get_stats(r.f, &st);
		CHECK(st.civ_unknown == 0);
	}

	//
	// Memory channels (phase 6): read all, a preset and an empty one; MAIN's VFO
	// written into 20; 10 recalled; 20 cleared and read again
	//
	{
		const struct want_mem ch2 = { 2, false, 7074000, "FT8 40M" };
		const struct want_mem ch4 = { 4, true, 0, "" };
		const struct want_mem ch20_empty = { 20, true, 0, "" };
		int first = 0;
		int count = 0;
		uint64_t main_hz;

		CHECK(link_memory_range(&first, &count) && first == 1 && count == 101);
		link_memory_read_all();
		CHECK(wait_view(p_link_memory, &ch2, 10.0, &v));
		CHECK(wait_view(p_link_memory, &ch4, 10.0, &v));

		fakerig_get_stats(r.f, &st);
		main_hz = st.freq_hz[st.selected];
		CHECK(link_memory_write(20) == 0);
		{
			const struct want_mem ch20 = { 20, false, main_hz, "" };

			CHECK(wait_rig(&r, p_rig_memory, &ch20, 5.0, &st));
		}
		CHECK(link_memory_recall(10) == 0);
		want = 14200000;
		CHECK(wait_rig(&r, st.selected == 0 ? p_rig_main_freq : p_rig_sub_freq, &want, 5.0, &st));
		CHECK(link_memory_clear(20) == 0);
		CHECK(wait_rig(&r, p_rig_memory, &ch20_empty, 5.0, &st));
		CHECK(wait_view(p_link_memory, &ch20_empty, 5.0, &v));
		fakerig_get_stats(r.f, &st);
		CHECK(st.civ_unknown == 0);
	}

	//
	// Scope fixed edges and scope during TX (phase 7): a default edge read; edge 1 of
	// the 11-15 MHz range set, on the rig and read back; MAIN in FIX with edge 1 shows
	// those edges; scope during TX set
	//
	{
		const struct want_edge e62 = { 6, 2, 11050000, 11350000 };
		const struct want_edge e61 = { 6, 1, 14000000, 14350000 };
		const struct want_value during_tx = { "Scope During TX", -1, { 0x01 }, 1 };
		uint64_t lo = 0;
		uint64_t hi = 0;

		CHECK(link_edge_ranges() == 12);
		CHECK(link_edge_range_hz(6, &lo, &hi) && lo == 11000000 && hi == 15000000);
		CHECK(link_fixed_edge_read(6, 2) == 0);
		CHECK(wait_view(p_link_edge, &e62, 5.0, &v));
		CHECK(link_fixed_edge_set(6, 1, 14000000, 14350000) == 0);
		CHECK(wait_rig(&r, p_rig_edge, &e61, 5.0, &st));
		CHECK(wait_view(p_link_edge, &e61, 5.0, &v));

		CHECK(link_set_freq(0, 14100000) == 0);
		CHECK(link_scope_set(0, "Scope Edge", 1) == 0);
		CHECK(link_scope_set(0, "Scope Mode", 1) == 0);
		CHECK(wait_view(p_main_row_edges, &e61, 5.0, &v));
		CHECK(link_scope_set(0, "Scope Mode", 0) == 0);

		CHECK(link_scope_set(0, "Scope During TX", 1) == 0);
		CHECK(wait_rig(&r, p_rig_value, &during_tx, 5.0, &st));
		fakerig_get_stats(r.f, &st);
		CHECK(st.civ_unknown == 0);
	}

	//
	// Remote (core addition 38): off, the rig in standby (silent), and the LAN connection
	// goes too (2026-12-12); connected again (the rig keeps its LAN in standby), on, back
	//
	{
		struct link_view w;

		CHECK(link_has_power());
		CHECK(link_power(false) == 0);
		CHECK(wait_rig(&r, p_rig_standby, NULL, 5.0, &st));
		sleep_ms(2500);
		link_poll(&w);
		CHECK(!w.open);
		link_wait();
		CHECK(link_open(&c, C_RIG_DIR, true) == 0);
		CHECK(wait_view(p_rig_gone, NULL, 10.0, &w));
		CHECK(link_power(true) == 0);
		CHECK(wait_rig(&r, p_rig_awake, NULL, 5.0, &st));
		CHECK(wait_view(p_ready, NULL, 15.0, &w));
	}
	//
	// Disconnect: the rig sees the client go
	//
	link_close();
	link_wait();
	sleep_ms(100);
	fakerig_get_stats(r.f, &st);
	CHECK(!st.client);
	rig_stop(&r);
}

//
// Wrong password: refused, the session ends as an authentication failure
//

static void test_refused(void)
{
	struct rig_thread r;
	struct conn c;
	struct link_view v;
	struct fakerig_stats st;

	if (rig_start(&r, "user", "secret") != 0) {
		G_FAILS++;
		return;
	}
	c = rig_conn(&r, "user", "wrong");
	CHECK(link_open(&c, C_RIG_DIR, false) == 0);
	CHECK(wait_view(p_ended, NULL, 10.0, &v));
	CHECK(v.reason == SESSION_REASON_AUTH);
	link_close();
	link_wait();
	fakerig_get_stats(r.f, &st);
	CHECK(st.logins_refused >= 1 && st.logins == 0);
	rig_stop(&r);

	//
	// The right password is let in
	//
	if (rig_start(&r, "user", "secret") != 0) {
		G_FAILS++;
		return;
	}
	c = rig_conn(&r, "user", "secret");
	CHECK(link_open(&c, C_RIG_DIR, false) == 0);
	CHECK(wait_view(p_ready, NULL, 10.0, &v));

	// No audio devices: no TX path, PTT refused and the rig stays in RX
	CHECK(link_ptt(true) != 0);
	link_poll(&v);
	CHECK(!v.ptt && !v.capture);
	link_close();
	rig_stop(&r);
}

//
// IC-9700 (core addition 45: band groups): MAIN and SUB never on one band. A band key
// for the other receiver's band makes that receiver the active one, a free band is
// tuned; tuning wraps within the band; dual watch off is MAIN alone
//

static bool p_sub_off(const struct link_view *v, const void *arg)
{
	(void)arg;
	return v->connected && v->radio.sub_off;
}

static void test_9700(void)
{
	struct rig_thread r;
	struct conn c;
	struct link_view v;
	struct fakerig_stats st;
	const uint64_t m145 = 145500000;
	const uint64_t s435 = 435000000;
	const uint64_t m1240 = 1240000000;

	if (rig_start_file(&r, "user", "pass", C_RIG_DIR "/IC-9700.rig") != 0) {
		G_FAILS++;
		return;
	}
	G_RIG_FOR_VALUES = &r;
	c = rig_conn(&r, "user", "pass");
	CHECK(link_open(&c, C_RIG_DIR, false) == 0);
	CHECK(wait_view(p_ready, NULL, 10.0, &v));
	CHECK(wait_view(p_main_freq, &m145, 5.0, &v));
	CHECK(wait_view(p_sub_freq, &s435, 10.0, &v));	/* SUB read (dual watch on) */
	CHECK(!v.radio.sub_off);

	// 430 on MAIN while SUB is on 70 cm (core addition 47): the bands exchanged, as the
	// rig's CHANGE, MAIN (the TX band) on 435, SUB on 145, MAIN still selected
	CHECK(link_band_key(0, "430") == 0);
	CHECK(wait_rig(&r, p_rig_main_freq, &s435, 5.0, &st));
	CHECK(wait_rig(&r, p_rig_sub_freq, &m145, 5.0, &st));
	CHECK(!p_rig_sub_selected(&st, NULL));
	CHECK(wait_view(p_main_freq, &s435, 5.0, &v));
	CHECK(wait_view(p_sub_freq, &m145, 10.0, &v));

	// SUB selected, 430 on SUB (MAIN's band): MAIN selected, no exchange
	CHECK(link_control_set(CTL_SELECT, 0, 1) == 0);
	CHECK(wait_rig(&r, p_rig_sub_selected, NULL, 5.0, &st));
	CHECK(wait_view(p_selected_is, &(const int){ 1 }, 5.0, &v));
	CHECK(link_band_key(1, "430") == 0);
	CHECK(wait_view(p_selected_is, &(const int){ 0 }, 5.0, &v));
	CHECK(wait_rig(&r, p_rig_main_freq, &s435, 5.0, &st) && st.freq_hz[1] == m145 && st.selected == 0);

	// Back as before for what follows: MAIN 145, SUB 435
	CHECK(link_band_key(0, "144") == 0);
	CHECK(wait_rig(&r, p_rig_main_freq, &m145, 5.0, &st));
	CHECK(wait_rig(&r, p_rig_sub_freq, &s435, 5.0, &st));
	CHECK(wait_view(p_main_freq, &m145, 5.0, &v));
	CHECK(wait_view(p_sub_freq, &s435, 10.0, &v));

	// 1200, a free band: MAIN to 23 cm (its band stacking register: the band start here)
	CHECK(link_band_key(0, "1200") == 0);
	CHECK(wait_rig(&r, p_rig_main_freq, &m1240, 5.0, &st));
	CHECK(st.freq_hz[1] == s435);

	// Tuning wraps within the band: 147.9999 two 100 Hz steps up is 144.0001
	{
		const uint64_t top = 147999900;
		const uint64_t wrapped = 144000100;

		CHECK(link_set_freq(0, top) == 0);
		CHECK(wait_rig(&r, p_rig_main_freq, &top, 5.0, &st));
		CHECK(wait_view(p_main_freq, &top, 5.0, &v));
		link_set_step(0, 100);
		CHECK(link_tune(0, 2) == 0);
		CHECK(wait_rig(&r, p_rig_main_freq, &wrapped, 5.0, &st));
	}

	// Dual watch off: MAIN alone, SUB shown off
	CHECK(link_control_set(CTL_DUAL_W, 0, 0) == 0);
	CHECK(wait_view(p_sub_off, NULL, 5.0, &v));

	link_close();
	link_wait();
	rig_stop(&r);
}

//
// DUAL-W across a reconnect (2026-12-08): the rig's dual watch read again and the key
// usable on the second connection as on the first
//

static bool p_dw_on(const struct link_view *v, const void *arg)
{
	(void)arg;
	return v->connected && v->radio.dual_watch.valid;
}

static void test_dw_reconnect(void)
{
	struct rig_thread r;
	struct conn c;
	struct link_view v;

	if (rig_start_file(&r, "user", "pass", C_RIG_DIR "/IC-785x.rig") != 0) {
		G_FAILS++;
		return;
	}
	G_RIG_FOR_VALUES = &r;
	c = rig_conn(&r, "user", "pass");
	for (int pass = 0; pass < 2; pass++) {
		CHECK(link_open(&c, C_RIG_DIR, false) == 0);
		CHECK(wait_view(p_ready, NULL, 10.0, &v));
		CHECK(link_has(CTL_DUAL_W));
		CHECK(wait_view(p_dw_on, NULL, 10.0, &v));
		link_close();
		link_wait();
	}
	rig_stop(&r);
}



//
// An IC-9700 in a DV gateway mode (libx6100_app addition 59): terminal mode shows as
// refusing 1, access point mode as 2, off again as 0
//

static bool p_refusing(const struct link_view *v, const void *arg)
{
	const int want = *(const int *)arg;

	return v->connected && v->radio.refusing.valid && v->radio.refusing.value == want;
}

static void test_9700_gateway(void)
{
	struct rig_thread r;
	struct conn c;
	struct link_view v;

	if (rig_start_file(&r, "user", "pass", C_RIG_DIR "/IC-9700.rig") != 0) {
		G_FAILS++;
		return;
	}
	G_RIG_FOR_VALUES = &r;
	c = rig_conn(&r, "user", "pass");
	CHECK(link_open(&c, C_RIG_DIR, false) == 0);
	CHECK(wait_view(p_ready, NULL, 10.0, &v));

	fakerig_set_gateway(r.f, 1);
	CHECK(wait_view(p_refusing, &(const int){ 1 }, 20.0, &v));
	fakerig_set_gateway(r.f, 0);
	CHECK(wait_view(p_refusing, &(const int){ 0 }, 20.0, &v));
	fakerig_set_gateway(r.f, 2);
	CHECK(wait_view(p_refusing, &(const int){ 2 }, 20.0, &v));
	fakerig_set_gateway(r.f, 0);
	CHECK(wait_view(p_refusing, &(const int){ 0 }, 20.0, &v));

	link_close();
	link_wait();
	rig_stop(&r);
}

//
// GROUP up on an IC-705 (libx6100_app addition 60): Memory Group set to 00 01 on the rig,
// the group shown as 1
//

static bool p_mem_group(const struct link_view *v, const void *arg)
{
	return v->connected && v->radio.mem_group.valid && v->radio.mem_group.value == *(const int *)arg;
}

static bool p_one_ready(const struct link_view *v, const void *arg)
{
	(void)arg;
	return v->connected && v->radio.rig_valid && v->radio.rx[0].freq_valid[0];
}

static bool p_rig_bytes(struct rig_thread *r, const char *type, const uint8_t *want, size_t n)
{
	uint8_t got[32];
	size_t len = 0;

	return fakerig_value(r->f, type, -1, got, sizeof(got), &len) && len == n && memcmp(got, want, n) == 0;
}

static void test_705_group(void)
{
	static const uint8_t C_G01[] = { 0x00, 0x01 };
	struct rig_thread r;
	struct conn c;
	struct link_view v;
	bool set = false;

	if (rig_start_file(&r, "user", "pass", C_RIG_DIR "/IC-705.rig") != 0) {
		G_FAILS++;
		return;
	}
	G_RIG_FOR_VALUES = &r;
	c = rig_conn(&r, "user", "pass");
	CHECK(link_open(&c, C_RIG_DIR, false) == 0);
	CHECK(wait_view(p_one_ready, NULL, 10.0, &v));
	CHECK(link_has_command("Memory Group"));
	CHECK(link_memory_group_step(1) == 0);
	CHECK(wait_view(p_mem_group, &(const int){ 1 }, 5.0, &v));
	for (int i = 0; i < 100 && !set; i++) {
		set = p_rig_bytes(&r, "Memory Group", C_G01, sizeof(C_G01));
		if (!set)
			sleep_ms(50);
	}
	CHECK(set);

	link_close();
	link_wait();
	rig_stop(&r);
}

//
// A band stacking register picked from the list brings its tone and duplex (libx6100_app
// addition 61): the 2 m register read with TONE 77.0 and DUP+, the rig changed after, the
// pick sets them back
//

static bool wait_rig_bytes(struct rig_thread *r, const char *type, const uint8_t *want, size_t n)
{
	for (int i = 0; i < 100; i++) {
		if (p_rig_bytes(r, type, want, n))
			return true;
		sleep_ms(50);
	}
	return false;
}

static void test_9700_reg_tone(void)
{
	static const uint8_t C_TONE_ON[] = { 0x01 };
	static const uint8_t C_TONE_OFF[] = { 0x00 };
	static const uint8_t C_T770[] = { 0x00, 0x07, 0x70 };
	static const uint8_t C_T885[] = { 0x00, 0x08, 0x85 };
	static const uint8_t C_DUP_PLUS[] = { 0x12 };
	static const uint8_t C_SIMPLEX[] = { 0x10 };
	struct rig_thread r;
	struct conn c;
	struct link_view v;
	struct radio_band_stack regs[3];
	int bsr;
	int n = 0;

	if (rig_start_file(&r, "user", "pass", C_RIG_DIR "/IC-9700.rig") != 0) {
		G_FAILS++;
		return;
	}
	G_RIG_FOR_VALUES = &r;
	c = rig_conn(&r, "user", "pass");
	CHECK(link_open(&c, C_RIG_DIR, false) == 0);
	CHECK(wait_view(p_ready, NULL, 10.0, &v));

	fakerig_set_value(r.f, "Tone Squelch Type", -1, C_TONE_ON, 1);
	fakerig_set_value(r.f, "Tone Frequency", -1, C_T770, 3);
	fakerig_set_value(r.f, "Split/Duplex", -1, C_DUP_PLUS, 1);
	bsr = link_band_regs_read("144");
	CHECK(bsr > 0);
	for (int i = 0; i < 100 && n == 0; i++) {
		n = link_band_regs(bsr, regs);
		if (n == 0)
			sleep_ms(50);
	}
	CHECK(n > 0 && regs[0].valid);
	CHECK(regs[0].tone_valid && regs[0].tone_mode == 1 && regs[0].tone_tenths == 770);
	CHECK(regs[0].dup_valid && regs[0].duplex == 2 && regs[0].offset_hz == 600000);

	fakerig_set_value(r.f, "Tone Squelch Type", -1, C_TONE_OFF, 1);
	fakerig_set_value(r.f, "Tone Frequency", -1, C_T885, 3);
	fakerig_set_value(r.f, "Split/Duplex", -1, C_SIMPLEX, 1);
	CHECK(link_band_reg_go(0, &regs[0]) == 0);
	CHECK(wait_rig_bytes(&r, "Tone Squelch Type", C_TONE_ON, 1));
	CHECK(wait_rig_bytes(&r, "Tone Frequency", C_T770, 3));
	CHECK(wait_rig_bytes(&r, "Split/Duplex", C_DUP_PLUS, 1));

	link_close();
	link_wait();
	rig_stop(&r);
}

//
// D-STAR routes on a fake IC-9700 (libx6100_app additions 63, 64): the call signs read,
// gateway CQ and a reflector link set from the repeater in R1, read back
//

static bool p_dv_read(const struct link_view *v, const void *arg)
{
	(void)arg;
	return v->connected && v->radio.dv.tx_valid && v->radio.dv.my_valid;
}

static bool p_dv_ur(const struct link_view *v, const void *arg)
{
	return v->connected && v->radio.dv.tx_valid && strcmp(v->radio.dv.ur, (const char *)arg) == 0;
}

// Addition 69: the caller heard in DV, as read with 20 00 / 01 / 02
// Addition 70: the D-PRS position of the station heard
// Addition 71: the rig's own position
static bool p_my_pos(const struct link_view *v, const void *arg)
{
	(void)arg;
	return v->connected && v->radio.dv.my_pos_valid;
}

static bool p_dv_gps(const struct link_view *v, const void *arg)
{
	return v->connected && v->radio.dv.gps_valid && strcmp(v->radio.dv.gps_locator, (const char *)arg) == 0 &&
		v->radio.dv.gps_msg_valid;
}

static bool p_dv_heard(const struct link_view *v, const void *arg)
{
	return v->connected && v->radio.dv.rx_valid && strcmp(v->radio.dv.rx_call, (const char *)arg) == 0 &&
		v->radio.dv.rx_msg_valid && v->radio.dv.rx_status.valid;
}

// Addition 79: the access repeater the rig sits on, by its R1
static bool p_dv_acc(const struct link_view *v, const void *arg)
{
	return v->connected && v->dv_acc_valid && strcmp(v->dv_acc.rpt, (const char *)arg) == 0;
}

static bool p_dv_acc_70(const struct link_view *v, const void *arg)
{
	return p_dv_acc(v, arg) && v->dv_acc.offset_hz == 1600000u;
}

static bool p_dv_r1(const struct link_view *v, const void *arg)
{
	return v->connected && v->radio.dv.tx_valid && strcmp(v->radio.dv.r1, (const char *)arg) == 0;
}

static void test_9700_dv(void)
{
	static const uint8_t C_GW[] = "CQCQCQ  PI1FAK BPI1FAK G";
	static const uint8_t C_LINK[] = "REF030CLPI1FAK BPI1FAK G";
	struct rig_thread r;
	struct conn c;
	struct link_view v;

	if (rig_start_file(&r, "user", "pass", C_RIG_DIR "/IC-9700.rig") != 0) {
		G_FAILS++;
		return;
	}
	G_RIG_FOR_VALUES = &r;
	c = rig_conn(&r, "user", "pass");
	CHECK(link_open(&c, C_RIG_DIR, false) == 0);
	CHECK(wait_view(p_ready, NULL, 10.0, &v));
	CHECK(wait_view(p_dv_read, NULL, 10.0, &v));
	CHECK(strcmp(v.radio.dv.my, "PA0FAK  ") == 0 && strcmp(v.radio.dv.r1, "PI1FAK B") == 0);

	CHECK(link_dv_route(DV_GATEWAY, NULL) == 0);
	CHECK(wait_rig_bytes(&r, "DV TX Call", C_GW, 24));
	CHECK(wait_view(p_dv_ur, "CQCQCQ  ", 10.0, &v) && strcmp(v.radio.dv.r2, "PI1FAK G") == 0);
	CHECK(link_dv_route(DV_LINK, "REF030 C") == 0);
	CHECK(wait_rig_bytes(&r, "DV TX Call", C_LINK, 24));
	CHECK(wait_view(p_dv_ur, "REF030CL", 10.0, &v));
	CHECK(link_dv_route(DV_LINK, "REF030") == -2);		/* no module */

	// Addition 69: a station heard while in DV (fakerig answers 20 xx in DV only)
	fakerig_set_mode(r.f, 0, 17);
	fakerig_set_dv_heard(r.f, "PA3XYZ  9700CQCQCQ  PI1FAK BPI1FAK G", "hello", true);
	CHECK(wait_view(p_dv_heard, "PA3XYZ  ", 10.0, &v));
	CHECK(strcmp(v.radio.dv.rx_note, "9700") == 0 && strcmp(v.radio.dv.rx_ur, "CQCQCQ  ") == 0);
	CHECK(strcmp(v.radio.dv.rx_r1, "PI1FAK B") == 0 && strcmp(v.radio.dv.rx_r2, "PI1FAK G") == 0);
	CHECK(strncmp(v.radio.dv.rx_msg, "hello", 5) == 0 && v.radio.dv.rx_status.value == 0x50);
	CHECK(!v.radio.refusing.valid || v.radio.refusing.value == 0);
	CHECK(wait_view(p_dv_gps, "JO22NC", 10.0, &v));
	CHECK(strcmp(v.radio.dv.gps_call, "PA3XYZ-7") == 0 && v.radio.dv.gps_course == 90 && v.radio.dv.gps_speed_tenths == 105);
	CHECK(strcmp(v.radio.dv.gps_msg, "fakerig mobile") == 0);
	CHECK(wait_view(p_my_pos, NULL, 15.0, &v));
	CHECK(v.radio.dv.my_lat > 52.36 && v.radio.dv.my_lat < 52.37 && strcmp(v.radio.dv.my_locator, "JO22KI") == 0);

	// Addition 79: the access repeater learned (DV, R1, DUP-, the band's offset), then
	// another one picked: VFO mode, its frequency and shift, R1 / R2, the route kept
	{
		static const uint8_t C_DUP_MINUS[] = { 0x11 };
		const struct dv_access pick = { "PI2XYZ B", 145737500u, 1, 600000u };
		const uint8_t dup = 0x11;

		fakerig_set_freq(r.f, 0, 430475000u);
		fakerig_set_value(r.f, "Split/Duplex", -1, &dup, 1);
		// The offset is read in turn (0C): the band's 1.6 MHz may follow the old band's
		CHECK(wait_view(p_dv_acc_70, "PI1FAK B", 10.0, &v));
		CHECK(v.dv_acc.freq_hz == 430475000u && v.dv_acc.duplex == 1 && v.dv_acc.offset_hz == 1600000u);
		fakerig_select(r.f, 1);
		CHECK(wait_view(p_selected_is, &(const int){ 1 }, 5.0, &v));
		CHECK(link_dv_access(&pick) == -2);		/* SUB selected: rx[0] is not MAIN */
		fakerig_select(r.f, 0);
		CHECK(wait_view(p_selected_is, &(const int){ 0 }, 5.0, &v));
		CHECK(link_dv_access(&pick) == 0);
		CHECK(wait_view(p_main_freq, &pick.freq_hz, 10.0, &v));
		CHECK(wait_view(p_dv_r1, "PI2XYZ B", 10.0, &v));
		CHECK(strcmp(v.radio.dv.ur, "REF030CL") == 0 && strcmp(v.radio.dv.r2, "PI2XYZ G") == 0);
		CHECK(wait_rig_bytes(&r, "Split/Duplex", C_DUP_MINUS, 1));
	}

	// WRITE and CLEAR on the IC-9700 (its rig file had no Memory Write / Clear: nothing
	// was sent, trace 2026-12-12)
	{
		struct fakerig_stats st;
		const struct want_mem ch47_empty = { 47, true, 0, "" };

		fakerig_get_stats(r.f, &st);
		{
			const struct want_mem ch47 = { 47, false, st.freq_hz[st.selected], "" };

			CHECK(link_memory_write(47) == 0);
			CHECK(wait_rig(&r, p_rig_memory, &ch47, 5.0, &st));
		}
		CHECK(link_memory_clear(47) == 0);
		CHECK(wait_rig(&r, p_rig_memory, &ch47_empty, 5.0, &st));
	}

	link_close();
	link_wait();
	rig_stop(&r);
}
//
// IC-9700 firmware rules in fakerig (a CI-V study of firmware E1.50): raw CI-V through the
// test hook, frame by frame. The rig is A2, the controller E0
//

#define C_9700		0xa2

// The rig's answer to one frame: its bytes in out, how many
static size_t civ9700(struct fakerig *f, const uint8_t *body, size_t n, uint8_t *out, size_t max)
{
	uint8_t in[256];

	in[0] = 0xfe;
	in[1] = 0xfe;
	in[2] = C_9700;
	in[3] = 0xe0;
	memcpy(in + 4, body, n);
	in[4 + n] = 0xfd;
	return fakerig_civ_exchange(f, in, n + 5, out, max);
}

// FE FE E0 A2 FA FD (or FB)
static bool is_ack(const uint8_t *a, size_t n, uint8_t code)
{
	return n == 6 && a[0] == 0xfe && a[1] == 0xfe && a[2] == 0xe0 && a[3] == C_9700 && a[4] == code &&
		a[5] == 0xfd;
}

#define FA(f, ...) do { \
		const uint8_t b_[] = { __VA_ARGS__ }; \
		uint8_t o_[256]; \
		const size_t n_ = civ9700((f), b_, sizeof(b_), o_, sizeof(o_)); \
		CHECK(is_ack(o_, n_, 0xfa)); \
	} while (0)

#define FB(f, ...) do { \
		const uint8_t b_[] = { __VA_ARGS__ }; \
		uint8_t o_[256]; \
		const size_t n_ = civ9700((f), b_, sizeof(b_), o_, sizeof(o_)); \
		CHECK(is_ack(o_, n_, 0xfb)); \
	} while (0)

#define SILENT(f, ...) do { \
		const uint8_t b_[] = { __VA_ARGS__ }; \
		uint8_t o_[256]; \
		CHECK(civ9700((f), b_, sizeof(b_), o_, sizeof(o_)) == 0); \
	} while (0)

// The answer is exactly FE FE E0 A2, these bytes, FD
#define ANSWER(f, body, ...) do { \
		const uint8_t b_[] = body; \
		const uint8_t w_[] = { 0xfe, 0xfe, 0xe0, C_9700, __VA_ARGS__, 0xfd }; \
		uint8_t o_[256]; \
		const size_t n_ = civ9700((f), b_, sizeof(b_), o_, sizeof(o_)); \
		CHECK(n_ == sizeof(w_) && memcmp(o_, w_, sizeof(w_)) == 0); \
	} while (0)

#define B(...) { __VA_ARGS__ }

static void test_9700_rules(void)
{
	struct fakerig_opts o;
	struct fakerig *f = NULL;
	struct fakerig_stats st;
	char err[256];
	uint8_t out[256];
	size_t n;

	memset(&o, 0, sizeof(o));
	o.rig_path = C_RIG_DIR "/IC-9700.rig";
	if (fakerig_open(&f, &o, err, sizeof(err)) != 0) {
		fprintf(stderr, "test_9700_rules: %s\n", err);
		G_FAILS++;
		return;
	}

	// No table entry: above 28, 12 and 1D refused; F0 and up ignored; 00 / 01 never answered
	FA(f, 0x30);
	FA(f, 0x28 + 1);
	FA(f, 0x12);
	FA(f, 0x1d);
	SILENT(f, 0xf0);
	SILENT(f, 0xff, 0x01);
	SILENT(f, 0x00, 0x00, 0x00, 0x50, 0x45, 0x01);
	SILENT(f, 0x01, 0x05, 0x01);

	// Memory mode, as the IC-9700 (trace 2026-12-12): a channel selected enters it, MW is
	// refused there; VFO Mode (07) leaves it, MW then writes the VFO into the channel
	FB(f, 0x08, 0x00, 0x47);
	FA(f, 0x09);
	FB(f, 0x07);
	FB(f, 0x09);

	// One FE syncs, several do too
	{
		const uint8_t one[] = { 0xfe, C_9700, 0xe0, 0x27, 0x13, 0xfd };
		const uint8_t many[] = { 0xfe, 0xfe, 0xfe, 0xfe, 0xfe, C_9700, 0xe0, 0x27, 0x13, 0xfd };

		n = fakerig_civ_exchange(f, one, sizeof(one), out, sizeof(out));
		CHECK(n == 8 && out[4] == 0x27 && out[5] == 0x13 && out[6] == 0x00);
		n = fakerig_civ_exchange(f, many, sizeof(many), out, sizeof(out));
		CHECK(n == 8 && out[4] == 0x27 && out[5] == 0x13);
	}

	// A frame over 0x80 bytes and one under 4 at its FD are dropped
	{
		uint8_t big[0x81];
		const uint8_t tiny[] = { 0xfe, C_9700, 0xfd };

		memset(big, 0x00, sizeof(big));
		big[0] = 0xfe;
		big[1] = 0xfe;
		big[2] = C_9700;
		big[3] = 0xe0;
		big[4] = 0x14;
		big[5] = 0x01;
		big[sizeof(big) - 1] = 0xfd;
		CHECK(fakerig_civ_exchange(f, big, sizeof(big), out, sizeof(out)) == 0);
		big[0x7f] = 0xfd;	/* 0x80 bytes: taken (refused: 14 01 with a long value) */
		CHECK(fakerig_civ_exchange(f, big, 0x80, out, sizeof(out)) > 0);
		CHECK(fakerig_civ_exchange(f, tiny, sizeof(tiny), out, sizeof(out)) == 0);
	}

	// 07 D1 refused while dual watch (16 59) is off
	FB(f, 0x16, 0x59, 0x00);
	FA(f, 0x07, 0xd1);
	FB(f, 0x16, 0x59, 0x01);
	FB(f, 0x07, 0xd1);

	// SUB (selected) onto MAIN's band: refused, nothing swapped
	FA(f, 0x05, 0x00, 0x00, 0x60, 0x45, 0x01);
	fakerig_get_stats(f, &st);
	CHECK(st.freq_hz[0] == 145500000 && st.freq_hz[1] == 435000000);
	FB(f, 0x07, 0xd0);

	// Satellite mode on: 25, 26, 07 01, 0C refused, 0F reads 00; 16 5A refused in TX
	FB(f, 0x16, 0x5a, 0x01);
	FA(f, 0x25, 0x00);
	FA(f, 0x26, 0x00);
	FA(f, 0x07, 0x01);
	FA(f, 0x0c);
	ANSWER(f, B(0x0f), 0x0f, 0x00);
	fakerig_set_transmit(f, true);
	FA(f, 0x16, 0x5a, 0x00);
	fakerig_set_transmit(f, false);
	FB(f, 0x16, 0x5a, 0x00);
	n = civ9700(f, (const uint8_t[]){ 0x25, 0x00 }, 2, out, sizeof(out));
	CHECK(n > 6 && out[4] == 0x25);

	// 20 03 / 20 04 in DV: read with 02 alone, FF with nobody heard; 02 00 refused, as the
	// IC-9700 (2026-12-16)
	fakerig_set_mode(f, 0, 17);
	fakerig_select(f, 0);
	ANSWER(f, B(0x20, 0x03, 0x02), 0x20, 0x03, 0x02, 0xff);
	FA(f, 0x20, 0x03, 0x02, 0x00);
	ANSWER(f, B(0x20, 0x04, 0x02), 0x20, 0x04, 0x02, 0xff);

	// 1A 01: band codes 00 and 04 refused; a register answers band, register and 47 bytes
	FA(f, 0x1a, 0x01, 0x00, 0x01);
	FA(f, 0x1a, 0x01, 0x04, 0x01);
	n = civ9700(f, (const uint8_t[]){ 0x1a, 0x01, 0x01, 0x01 }, 4, out, sizeof(out));
	CHECK(n == 4 + 2 + 2 + 47 + 1 && out[6] == 0x01 && out[7] == 0x01);	/* band, register, 47 field bytes */

	// 1A 00: groups 01-03, channels 0001-0107, a blank channel FF; 1A 07: 0001-0099
	ANSWER(f, B(0x1a, 0x00, 0x01, 0x01, 0x07), 0x1a, 0x00, 0x01, 0x01, 0x07, 0xff);
	ANSWER(f, B(0x1a, 0x00, 0x03, 0x00, 0x01), 0x1a, 0x00, 0x03, 0x00, 0x01, 0xff);
	FA(f, 0x1a, 0x00, 0x04, 0x00, 0x01);
	FA(f, 0x1a, 0x00, 0x00, 0x00, 0x01);
	FA(f, 0x1a, 0x00, 0x01, 0x01, 0x08);
	ANSWER(f, B(0x1a, 0x07, 0x00, 0x99), 0x1a, 0x07, 0x00, 0x99, 0xff);
	FA(f, 0x1a, 0x07, 0x01, 0x00);
	FA(f, 0x1a, 0x07, 0x00, 0x00);

	// 1A 05 0129 (CI-V Link / Unlink) read only; 27 13 accepts 00 only, reads 00
	ANSWER(f, B(0x1a, 0x05, 0x01, 0x29), 0x1a, 0x05, 0x01, 0x29, 0x00);
	FA(f, 0x1a, 0x05, 0x01, 0x29, 0x01);
	ANSWER(f, B(0x27, 0x13), 0x27, 0x13, 0x00);
	FB(f, 0x27, 0x13, 0x00);
	FA(f, 0x27, 0x13, 0x01);

	fakerig_close(f);
}

int main(void)
{
	// RX audio through SDL without a sound card
	setenv("SDL_AUDIODRIVER", "dummy", 1);
	test_session();
	test_refused();
	test_9700();
	test_dw_reconnect();
	test_9700_rules();
	test_9700_gateway();
	test_705_group();
	test_9700_reg_tone();
	test_9700_dv();

	if (G_FAILS != 0) {
		fprintf(stderr, "test_fakerig: %d failed\n", G_FAILS);
		return EXIT_FAILURE;
	}
	printf("test_fakerig: ok\n");
	return EXIT_SUCCESS;
}
