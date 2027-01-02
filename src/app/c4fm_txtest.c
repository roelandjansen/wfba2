// SPDX-License-Identifier: GPL-3.0-or-later
//
// The C4FM transmit test. See c4fm_txtest.h.
//

#include "app/c4fm_txtest.h"

#include <stdio.h>
#include <string.h>

#include "app/log.h"
#include "core/fdv.h"
#include "core/session.h"
#include "core/tx_audio.h"
#include "core/udp_socket.h"	/* clock_mono_ms */
#include "core/ysf_tx.h"

#define C_FRAMES	100		/* 10 s */
#define C_MODE_MS	2500		/* the rig in FM-D by then */
#define C_KEY_MS	2000		/* keyed by then */
#define C_SEND_MS	15000		/* all sent by then, or no audio goes out */
#define C_TAIL_MS	500		/* the last of it through the network and the rig's buffer */
#define C_BACK_MS	300		/* receiving again for this long before the mode goes back */
#define C_BACK_MAX_MS	2000
#define C_NOTE_MS	15000		/* how it ended stays readable this long */

enum step {
	STEP_IDLE,
	STEP_START,		/* pressed: looked at in the next pass */
	STEP_MODE,		/* FM-D asked for */
	STEP_KEY,		/* PTT asked for */
	STEP_SEND,
	STEP_TAIL,
	STEP_BACK,		/* unkeyed: the mode goes back once it receives */
};

static struct {
	enum step step;
	bool stop;		/* pressed again */
	int64_t since;		/* this step began */
	struct ysf_tx tx;
	char notice[64];	/* the core's last one before */

	//
	// MAIN's mode before, put back after
	//
	bool put_back;
	char mode[RADIO_NAME_LEN];
	int num;
	int slot;
	int data;
	int filter;

	//
	// Settings
	//
	int level_db;
	bool fm_d;
	bool invert;
	bool deemph;

	//
	// For the window
	//
	char note[128];
	bool bad;
	int64_t note_ms;
} G = { .level_db = -12, .fm_d = true };

static void fill(void *ud, float *out, size_t n, uint32_t rate)
{
	(void)ud;
	ysf_tx_fill(&G.tx, out, n, rate);
}

static const struct tx_audio_source C_SOURCE = { fill, NULL };

static void go(enum step step)
{
	G.step = step;
	G.since = clock_mono_ms();
}

static void note(bool bad, const char *text)
{
	snprintf(G.note, sizeof(G.note), "%s", text);
	G.bad = bad;
	G.note_ms = clock_mono_ms();
	log_msg("C4FM transmit test: %s", text);
}

static void restore_mode(void)
{
	if (G.put_back && link_session() != NULL)
		link_set_mode_name(0, G.mode, G.data, G.filter);
	G.put_back = false;
}

// Unkeyed and the microphone back, from any step; the mode once the rig receives again
static void finish(bool bad, const char *text)
{
	struct session *s = link_session();
	const bool keyed = G.step >= STEP_KEY;

	if (s != NULL) {
		if (keyed)
			link_ptt(false);
		tx_set_source(s, NULL);
	}
	if (keyed && G.put_back)
		go(STEP_BACK);
	else {
		restore_mode();
		G.step = STEP_IDLE;
	}
	note(bad, text);
}

static void start(const struct link_view *v)
{
	const int i = v->connected ? link_rx_index(&v->radio, 0) : -1;
	const struct radio_mode *m = i >= 0 && i < RADIO_MAX_RX ? &v->radio.rx[i].mode[0] : NULL;

	if (!v->connected)
		finish(true, "the rig is not connected");
	else if (fdv_callsign()[0] == '\0')
		finish(true, "no call sign: MY CALL in the FreeDV window");
	else if (!v->capture || !v->tx_available)
		finish(true, "no TX audio on this connection (TX codec, microphone)");
	else if (v->ptt)
		finish(true, "the rig is transmitting already");
	else if (m == NULL || !m->valid)
		finish(true, "MAIN's mode is not known yet");
	else if (strncmp(m->name, "DV", 2) == 0)
		finish(true, "leave DV first: its repeater could not be put back");
	else if (link_set_mode_name(0, "FM", G.fm_d ? 1 : 0, 1) != 0)
		finish(true, "this rig has no FM");
	else {
		snprintf(G.mode, sizeof(G.mode), "%s", m->name);
		G.num = m->num;
		G.slot = i;
		G.data = m->data;
		G.filter = m->filter;
		G.put_back = true;
		snprintf(G.notice, sizeof(G.notice), "%s", v->tx_notice);
		go(STEP_MODE);
	}
}

// Why the rig stopped or did not start: what the core says since the press, else text
static const char *why(const struct link_view *v, const char *text)
{
	return v->tx_notice[0] != '\0' && strcmp(v->tx_notice, G.notice) != 0 ? v->tx_notice : text;
}

static void key(void)
{
	struct ysf_tx_opt o = { .level_db = G.level_db, .invert = G.invert, .deemph = G.deemph, .frames = C_FRAMES };
	int rc;

	snprintf(o.call, sizeof(o.call), "%s", fdv_callsign());
	ysf_tx_start(&G.tx, &o);
	tx_set_source(link_session(), &C_SOURCE);
	go(STEP_KEY);
	rc = link_ptt(true);
	if (rc != 0)
		finish(true, rc == SESSION_ERR_TX_INHIBIT ? "transmit is inhibited on this frequency or mode" :
			"the rig refused PTT");
}

void c4fm_txtest_press(void)
{
	if (G.step == STEP_IDLE)
		go(STEP_START);
	else
		G.stop = true;
}

void c4fm_txtest_pass(const struct link_view *v)
{
	const int64_t t = clock_mono_ms() - G.since;
	const struct radio_mode *m;
	char text[128];
	int i;

	if (G.step == STEP_IDLE) {
		G.stop = false;
		return;
	}
	if (G.step == STEP_BACK) {
		G.stop = false;
		if (!v->connected || (!v->ptt && t > C_BACK_MS) || t > C_BACK_MAX_MS) {
			restore_mode();
			G.step = STEP_IDLE;
		}
		return;
	}
	if (G.step != STEP_START && !v->connected) {
		finish(true, "the connection is gone");
		return;
	}
	if (G.stop) {
		G.stop = false;
		finish(false, "stopped");
		return;
	}
	switch (G.step) {
	case STEP_START:
		start(v);
		break;
	case STEP_MODE:
		i = link_rx_index(&v->radio, 0);
		m = i >= 0 && i < RADIO_MAX_RX ? &v->radio.rx[i].mode[0] : NULL;
		if (m != NULL && m->valid && strcmp(m->name, "FM") == 0 && (m->data > 0) == G.fm_d)
			key();
		else if (t > C_MODE_MS)
			finish(true, G.fm_d ? "the rig did not take FM-D" : "the rig did not take FM");
		break;
	case STEP_KEY:
		if (v->ptt) {
			snprintf(text, sizeof(text), "sending, %s in %s, level %d dB%s%s", G.tx.opt.call,
				G.fm_d ? "FM-D" : "FM", G.level_db,
				G.invert ? ", inverted" : "", G.deemph ? ", de-emphasis" : "");
			note(false, text);
			go(STEP_SEND);
		} else if (t > C_KEY_MS) {
			finish(true, why(v, "the rig did not transmit"));
		}
		break;
	case STEP_SEND:
		if (!v->ptt)
			finish(true, why(v, "unkeyed before the end"));
		else if (ysf_tx_done(&G.tx))
			go(STEP_TAIL);
		else if (t > C_SEND_MS)
			finish(true, "no TX audio went out: is there a microphone?");
		break;
	case STEP_TAIL:
		if (t > C_TAIL_MS)
			finish(false, "sent");
		break;
	default:
		break;
	}
}

void c4fm_txtest_stop(void)
{
	struct session *s = link_session();

	if (G.step != STEP_IDLE && G.step != STEP_BACK)
		note(false, "stopped");
	if (s != NULL) {
		if (G.step >= STEP_KEY)
			link_ptt(false);
		tx_set_source(s, NULL);
		if (G.put_back)
			session_at_end_mode(s, (uint8_t)G.slot, G.num, G.data, G.filter);
	}
	G.put_back = false;
	G.step = STEP_IDLE;
}

bool c4fm_txtest_running(void)
{
	return G.step != STEP_IDLE;
}

bool c4fm_txtest_note(char *out, size_t n)
{
	const bool show = G.note[0] != '\0' && (G.step != STEP_IDLE || clock_mono_ms() - G.note_ms < C_NOTE_MS);

	if (show)
		snprintf(out, n, "TEST TX: %s", G.note);
	else if (n > 0)
		out[0] = '\0';
	return show && G.bad;
}

int c4fm_txtest_level(void)
{
	return G.level_db;
}

void c4fm_txtest_set_level(int db)
{
	G.level_db = db > YSF_TX_LEVEL_MAX ? YSF_TX_LEVEL_MAX : db < C4FM_TXTEST_LEVEL_MIN ? C4FM_TXTEST_LEVEL_MIN : db;
}

bool c4fm_txtest_fm_d(void)
{
	return G.fm_d;
}

void c4fm_txtest_set_fm_d(bool on)
{
	G.fm_d = on;
}

bool c4fm_txtest_invert(void)
{
	return G.invert;
}

void c4fm_txtest_set_invert(bool on)
{
	G.invert = on;
}

bool c4fm_txtest_deemph(void)
{
	return G.deemph;
}

void c4fm_txtest_set_deemph(bool on)
{
	G.deemph = on;
}
