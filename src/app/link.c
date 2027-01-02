// SPDX-License-Identifier: GPL-3.0-or-later
//
// The one connection to a radio.
//
// RX audio: the libx6100_app SDL playback (platform/native/audio_sdl.c), opened
// before the session so its rate goes into the profile, attached once the session
// exists, and closed first on a disconnect: after audio_sdl_close() its callback no
// longer touches the session.
//
// TX audio (phase 5): the SDL capture device, opened with playback and closed with it.
// PTT is enabled with a heartbeat: link_poll() sends one while keyed, so the core
// drops PTT within C_PTT_HEARTBEAT_MS if the program stops polling. TX without a
// capture device (no microphone) is refused by the core: no TX path.
//
// Disconnect: session_disconnect() takes up to about two seconds (the sockets stay
// open to answer the radio, the disconnect goes out three times). It runs in a
// thread of its own; a new connect or the end of the program waits for it.
//

#include "app/link.h"

#include <inttypes.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

#include "app/log.h"
#include "core/fdv.h"
#include "core/fdv_rig.h"
#include "core/rig.h"
#include "core/rigfile.h"
#include "core/udp_socket.h"
#include "platform/native/audio_sdl.h"

#define C_DEV_RATE	48000u
#define C_PTT_HEARTBEAT_MS	1000
#define C_MEM_READS_A_POLL	8
#define C_BAND_WAIT_MS	1000	/* a band stacking register answer at the latest */

// A receiver's mode on a band, for the BAND keys without a band stacking register
struct band_mode {
	bool valid;
	int num;
	int data;
	int filter;
};

// A band stacking register read waiting for its answer (addition 39)
struct band_wait {
	bool active;
	int main_sub;
	int band;		/* rig file band */
	int bsr;
	uint32_t seq;		/* session_band_stack_seq when it was asked */
	uint64_t start;		/* the key's default frequency */
	int64_t until_ms;
};

struct link {
	struct session *s;
	char label[CONN_LABEL_MAX];

	// Option > Audio: the SDL device names the next connect opens, "" the default
	char audio_out[AUDIO_SDL_NAME_MAX];
	char audio_in[AUDIO_SDL_NAME_MAX];

	// AF / MUTE per receiver: wfba2's own level (session_set_rx_volume)
	int local_af[2];
	bool local_mute[2];
	bool fdv_mute[2];	/* FreeDV receive on that receiver (2026-12-24): its audio muted, the speech heard */
	bool c4fm_mute[2];		/* C4FM decoding (2027-01-02): the same */
	//
	// SQL and RF gain per receiver as last known (2026-12-22, for CHANGE): a band exchange rig
	// (IC-7110, 9700) answers them for the selected receiver only
	//
	int lvl[2][2];		/* [SQL, RF gain][MAIN, SUB] */
	bool lvl_ok[2][2];
	int lvl_sel;		/* the selected receiver the values were picked up for */
	int64_t lvl_sel_ms;	/* since then: picked up after C_LVL_SETTLE_MS (rx[] still the old band's before) */
	bool band_exchange;
	bool trace;		/* --trace: every CI-V frame on stderr (core addition 31) */
	uint8_t rx_codec;	/* the connection's RX codec: one channel mixes MAIN and SUB */
	bool mono_noted;	/* said once per connection that SUB has no channel of its own */
	bool audio;
	bool capture;		/* TX audio from the capture device */
	int tx_level;		/* LAN TX level, % */
	bool test_tone;
	bool last_ptt;
	uint32_t last_tx_notices;
	uint32_t last_ctl_rejected;	/* session_info.ctl_rejected as seen */
	int64_t close_at_ms;		/* power off: the link closed then (monotonic ms), 0 none (2026-12-12) */
	unsigned int rx_gain;		/* RX gain after AF, %, as last set (2026-12-12) */
	uint32_t ctl_notes;
	char ctl_note[96];
	uint32_t step_hz[2];	/* MAIN / SUB */
	struct radio_state last_radio_state;
	enum session_state last_state;
	enum session_reason last_reason;
	char last_status[CONTROL_STATUS_LEN];
	char last_radio[33];

	//
	// Background disconnect
	//
	pthread_t closer;
	bool closer_running;
	atomic_bool closer_done;

	//
	// Scope windows open: applied once connected with the receivers known
	//
	bool scope_main;
	bool scope_sub;
	bool scope_dirty;

	//
	// BAND keys: the rig's band stacking register of the band (addition 39), read and
	// waited for; without one (no register, no answer) the last frequency and mode of
	// each receiver on each rig file band
	//
	uint64_t band_hz[2][RIG_MAX_BANDS];
	struct band_mode band_mode[2][RIG_MAX_BANDS];
	struct band_wait band_wait;

	// An access repeater picked (addition 79): the rest at dva_at_ms (0 none); nothing
	// learned till dva_quiet_ms
	struct dv_access dva;
	int64_t dva_at_ms;
	int64_t dva_quiet_ms;

	//
	// Memory read-all in progress: the next channel and the end
	//
	int mem_next;
	int mem_end;
};

static void band_wait_check(void);

static struct link G_LINK = { .step_hz = { 100, 100 }, .local_af = { 255, 255 }, .band_exchange = true };

//
// Mapping
//

// The Icom RX codecs with two channels (MAIN left, SUB right): uLaw, PCM8, PCM16, Opus 2ch
static bool codec_two_channels(uint8_t codec)
{
	return codec == 0x08 || codec == 0x10 || codec == 0x20 || codec == 0x41;
}

void link_profile(const struct conn *c, const char *rig_dir, uint32_t dev_rate, uint32_t cap_rate,
		struct profile *out)
{
	memset(out, 0, sizeof(*out));
	snprintf(out->host, sizeof(out->host), "%s", c->host);
	out->port_control = c->port;
	snprintf(out->host_alt, sizeof(out->host_alt), "%s", c->host_alt);	/* tried when host gives no answer (core addition 93) */
	snprintf(out->username, sizeof(out->username), "%s", c->user);
	snprintf(out->password, sizeof(out->password), "%s", c->pass);
	snprintf(out->client_name, sizeof(out->client_name), "%s", c->client[0] != '\0' ? c->client : "wfba2");

	out->rx_codec = c->rx_codec;
	out->rx_sample = c->rx_rate;
	out->rx_latency = c->latency;
	out->tx_codec = c->tx_codec;
	out->tx_sample = c->tx_rate;
	out->tx_latency = c->latency;

	snprintf(out->rig_dir, sizeof(out->rig_dir), "%s", rig_dir);
	out->poll_ms = 0;

	//
	// RX audio when a playback device is open, TX audio when a capture device is; PTT
	// enabled with a heartbeat (link_poll sends it while keyed)
	//
	out->dev_rate = dev_rate;
	out->cap_rate = cap_rate;
	out->enable_ptt = true;
	out->ptt_timeout_enabled = c->ptt_timeout != 0;
	out->ptt_timeout_s = c->ptt_timeout != 0 ? c->ptt_timeout : 300;
	out->ptt_heartbeat_ms = C_PTT_HEARTBEAT_MS;
	out->mic_gain = c->mic_gain;
	out->rx_gain = c->rx_gain;	/* applied by the core at connect (2026-12-12) */
	out->lan_mod = c->lan_mod;
}

void link_describe(const struct session_info *info, const char *label, char *out, size_t size)
{
	const char *who = label[0] != '\0' ? label : "radio";

	switch (info->state) {
	case SESSION_IDLE:
	case SESSION_RESOLVING:
	case SESSION_CONNECTING:
		snprintf(out, size, "Connecting to %s: %s", who, info->status[0] != '\0' ? info->status : session_state_name(info->state));
		break;
	case SESSION_CONNECTED:
		snprintf(out, size, "Connected: %s%s%s%s", who, info->radio_name[0] != '\0' ? " - " : "", info->radio_name,
			info->host_alt ? " (internal address)" : "");
		break;
	case SESSION_RADIO_GONE:
		snprintf(out, size, "%s: radio not responding", who);
		break;
	case SESSION_LOST:
	case SESSION_FAILED:
		snprintf(out, size, "%s: %s (%s)", who, session_state_name(info->state), session_reason_name(info->reason));
		break;
	case SESSION_CLOSED:
	default:
		snprintf(out, size, "Disconnected");
		break;
	}
}

int link_rx_index(const struct radio_state *st, int main_sub)
{
	const bool sub_selected = st->rx_selected.valid && st->rx_selected.value == 1;

	if (st->receivers < 2)
		return 0;
	if (st->rx_absolute)	/* Command29: rx[0] / rx[1] are MAIN / SUB (core addition 34) */
		return main_sub;
	return sub_selected ? 1 - main_sub : main_sub;
}

//
// SQL and RF gain per receiver as last known (CHANGE crosses them, link_swap_main_sub)
//

#define C_LVL_SETTLE_MS	2000

static const enum ctl_id C_LEVELS[2] = { CTL_SQL, CTL_RF_GAIN };

static int lvl_index(enum ctl_id id)
{
	return id == CTL_SQL ? 0 : id == CTL_RF_GAIN ? 1 : -1;
}

// From link_poll: what the state holds for each receiver, once the selection is settled
static void lvl_pick_up(const struct radio_state *st)
{
	const int sel = st->rx_selected.valid ? st->rx_selected.value : 0;
	const int64_t t = clock_mono_ms();

	if (sel != G_LINK.lvl_sel || G_LINK.lvl_sel_ms == 0) {
		G_LINK.lvl_sel = sel;
		G_LINK.lvl_sel_ms = t;
		return;
	}
	if (t - G_LINK.lvl_sel_ms < C_LVL_SETTLE_MS)
		return;
	for (int k = 0; k < 2; k++)
		for (int ms = 0; ms < 2; ms++) {
			int v;

			if (ctl_get(st, C_LEVELS[k], link_rx_index(st, ms), &v)) {
				G_LINK.lvl[k][ms] = v;
				G_LINK.lvl_ok[k][ms] = true;
			}
		}
}

// A value set from here is the receiver's now
static void lvl_set(enum ctl_id id, int main_sub, int value)
{
	const int k = lvl_index(id);

	if (k < 0 || main_sub < 0 || main_sub > 1)
		return;
	G_LINK.lvl[k][main_sub] = value;
	G_LINK.lvl_ok[k][main_sub] = true;
}

//
static void scope_apply(void);
static bool scope_wanted(void);
static void memory_read_more(void);

//
// Background disconnect
//

static void *closer_main(void *arg)
{
	struct session *s = arg;

	session_disconnect(s);	/* PTT off, disconnect sent, sockets closed */
	atomic_store(&G_LINK.closer_done, true);
	return NULL;
}

void link_wait(void)
{
	if (!G_LINK.closer_running)
		return;
	pthread_join(G_LINK.closer, NULL);
	G_LINK.closer_running = false;
	log_msg("disconnected");
}

// A finished background disconnect is joined (no waiting)
static void reap_closer(void)
{
	if (G_LINK.closer_running && atomic_load(&G_LINK.closer_done))
		link_wait();
}

//
// Audio devices (Option > Audio): kept for the next connect
//

static const char *device_text(bool capture)
{
	const char *name = audio_sdl_device_opened(capture);

	return name[0] != '\0' ? name : capture ? "the default input" : "the default output";
}

void link_set_audio_devices(const char *out, const char *in)
{
	snprintf(G_LINK.audio_out, sizeof(G_LINK.audio_out), "%s", out != NULL ? out : "");
	snprintf(G_LINK.audio_in, sizeof(G_LINK.audio_in), "%s", in != NULL ? in : "");
}

size_t link_audio_devices(bool capture, char names[][AUDIO_SDL_NAME_MAX], size_t max)
{
	return audio_sdl_list(capture, names, max);
}

const char *link_audio_opened(bool capture)
{
	if (capture ? !G_LINK.capture : !G_LINK.audio)
		return NULL;
	return audio_sdl_device_opened(capture);
}

//
// AF / MUTE: the receiver's level in the RX audio, 0 while muted
//

static void local_apply(int ms)
{
	if (G_LINK.s != NULL)
		session_set_rx_volume(G_LINK.s, ms, (uint8_t)(G_LINK.local_mute[ms] || G_LINK.fdv_mute[ms] || G_LINK.c4fm_mute[ms] ? 0 : G_LINK.local_af[ms]));
}

void link_set_local_af(int main_sub, int level)
{
	if (main_sub < 0 || main_sub > 1)
		return;
	G_LINK.local_af[main_sub] = level < 0 ? 0 : level > 255 ? 255 : level;
	local_apply(main_sub);
}

void link_set_local_mute(int main_sub, bool on)
{
	if (main_sub < 0 || main_sub > 1)
		return;
	G_LINK.local_mute[main_sub] = on;
	local_apply(main_sub);
}

// FreeDV receive (2026-12-24): the receiver's audio muted while its speech is decoded; the
// MUTE button and AF stay as they are
void link_set_fdv_mute(int main_sub, bool on)
{
	if (main_sub < 0 || main_sub > 1)
		return;
	G_LINK.fdv_mute[main_sub] = on;
	local_apply(main_sub);
}

// C4FM receive (2027-01-02): as link_set_fdv_mute, of its own: both may run
void link_set_c4fm_mute(int main_sub, bool on)
{
	if (main_sub < 0 || main_sub > 1)
		return;
	G_LINK.c4fm_mute[main_sub] = on;
	local_apply(main_sub);
}

int link_local_af(int main_sub)
{
	return main_sub >= 0 && main_sub <= 1 ? G_LINK.local_af[main_sub] : 0;
}

bool link_local_mute(int main_sub)
{
	return main_sub >= 0 && main_sub <= 1 && G_LINK.local_mute[main_sub];
}

void link_set_band_exchange(bool on)
{
	G_LINK.band_exchange = on;
	if (G_LINK.s != NULL)
		session_set_band_exchange(G_LINK.s, on);
}

bool link_band_exchange(void)
{
	return G_LINK.band_exchange;
}

void link_set_trace(bool on)
{
	G_LINK.trace = on;
	if (G_LINK.s != NULL)
		session_set_trace(G_LINK.s, on);
}
//
// Lifecycle
//

int link_open(const struct conn *c, const char *rig_dir, bool audio)
{
	const struct session_hooks hooks = { NULL, NULL, NULL, NULL, NULL, NULL };
	struct profile p;
	uint32_t dev_rate = 0;
	uint32_t cap_rate = 0;

	if (G_LINK.s != NULL)
		link_close();
	link_wait();	/* the radio still closing our last session would refuse us */

	G_LINK.s = NULL;
	G_LINK.audio = false;
	memset(&G_LINK.band_wait, 0, sizeof(G_LINK.band_wait));
	G_LINK.capture = false;
	G_LINK.tx_level = (int)c->mic_gain;
	G_LINK.rx_gain = c->rx_gain;
	G_LINK.test_tone = false;
	G_LINK.mem_next = 0;
	G_LINK.mem_end = 0;
	G_LINK.last_ptt = false;
	G_LINK.last_tx_notices = 0;
	G_LINK.last_ctl_rejected = 0;
	G_LINK.close_at_ms = 0;
	memset(&G_LINK.last_radio_state, 0, sizeof(G_LINK.last_radio_state));
	G_LINK.last_state = SESSION_IDLE;
	G_LINK.last_reason = SESSION_REASON_NONE;
	G_LINK.last_status[0] = '\0';
	G_LINK.last_radio[0] = '\0';
	G_LINK.scope_dirty = true;
	snprintf(G_LINK.label, sizeof(G_LINK.label), "%.*s", (int)sizeof(G_LINK.label) - 1,
		c->label[0] != '\0' ? c->label : c->host);

	if (audio) {
		audio_sdl_set_device(false, G_LINK.audio_out);
		audio_sdl_set_device(true, G_LINK.audio_in);
		if (audio_sdl_open(C_DEV_RATE, &dev_rate) != 0) {
			log_msg("no audio output device: connecting without RX audio");
			dev_rate = 0;
		}
		if (audio_sdl_capture_open(C_DEV_RATE, &cap_rate) != 0) {
			log_msg("no audio input device: connecting without TX audio");
			cap_rate = 0;
		}
	}

	if (dev_rate != 0)
		log_msg("RX audio on %s", device_text(false));
	if (cap_rate != 0)
		log_msg("TX audio from %s", device_text(true));

	link_profile(c, rig_dir, dev_rate, cap_rate, &p);
	fdv_set_tx_latency((int)p.tx_latency);	/* RADE: PTT until the end of over is on the air */
	G_LINK.rx_codec = p.rx_codec;
	G_LINK.mono_noted = false;
	log_msg("connect %s (%s:%u%s%s as %s, rig files %s, RX audio %s at %u %%, TX audio %s)", G_LINK.label, p.host,
		(unsigned int)p.port_control, p.host_alt[0] != '\0' ? ", else " : "", p.host_alt, p.username, p.rig_dir,
		dev_rate != 0 ? "on" : "off", c->rx_gain,
		cap_rate != 0 ? "on" : "off");
	if (session_connect(&G_LINK.s, &p, &hooks) != 0) {
		G_LINK.s = NULL;
		if (cap_rate != 0)
			audio_sdl_capture_close();
		if (dev_rate != 0)
			audio_sdl_close();
		log_msg("connect %s: could not start the session", G_LINK.label);
		return -1;
	}
	session_set_step(G_LINK.s, G_LINK.step_hz[0]);
	local_apply(0);
	local_apply(1);
	session_set_band_exchange(G_LINK.s, G_LINK.band_exchange);
	session_set_trace(G_LINK.s, G_LINK.trace);
	session_set_scope_data(G_LINK.s, scope_wanted());
	if (dev_rate != 0) {
		audio_sdl_attach(G_LINK.s);
		G_LINK.audio = true;
	}
	if (cap_rate != 0) {
		audio_sdl_capture_attach(G_LINK.s);
		G_LINK.capture = true;
	}
	return 0;
}

void link_close(void)
{
	struct session *s = G_LINK.s;

	if (s == NULL)
		return;
	fdv_rig_end();	/* RADE V2's USB-D and filters: the rig back as it was, with the disconnect */
	log_msg("disconnect %s", G_LINK.label);
	if (G_LINK.capture)
		audio_sdl_capture_close();	/* first: the callbacks stop touching the session */
	if (G_LINK.audio)
		audio_sdl_close();
	G_LINK.capture = false;
	G_LINK.audio = false;
	memset(&G_LINK.band_wait, 0, sizeof(G_LINK.band_wait));
	G_LINK.s = NULL;

	link_wait();
	atomic_store(&G_LINK.closer_done, false);
	if (pthread_create(&G_LINK.closer, NULL, closer_main, s) == 0) {
		G_LINK.closer_running = true;
	} else {
		session_disconnect(s);	/* no thread: wait here */
		log_msg("disconnected");
	}
}

struct session *link_session(void)
{
	return G_LINK.s;
}

static void dva_step(void);

bool link_poll(struct link_view *out)
{
	struct session_info info;
	bool changed;

	reap_closer();
	if (G_LINK.s != NULL && G_LINK.close_at_ms != 0 && clock_mono_ms() >= G_LINK.close_at_ms) {
		G_LINK.close_at_ms = 0;
		log_msg("%s: rig in standby, disconnecting", G_LINK.label);
		link_close();
	}
	memset(out, 0, sizeof(*out));
	out->step_hz[0] = G_LINK.step_hz[0];
	out->step_hz[1] = G_LINK.step_hz[1];
	out->closing = G_LINK.closer_running;
	if (G_LINK.s == NULL) {
		out->state = SESSION_CLOSED;
		snprintf(out->text, sizeof(out->text), "%s", out->closing ? "Disconnecting..." : "Disconnected");
		changed = G_LINK.last_state != SESSION_CLOSED;
		G_LINK.last_state = SESSION_CLOSED;
		return changed;
	}

	band_wait_check();
	session_get_info(G_LINK.s, &info);
	out->open = true;
	out->audio = G_LINK.audio;
	out->state = info.state;
	out->reason = info.reason;
	out->connected = info.state == SESSION_CONNECTED;
	link_describe(&info, G_LINK.label, out->text, sizeof(out->text));

	//
	// Memory channels: the next few of a read-all
	//
	if (out->connected)
		memory_read_more();

	//
	// TX: the state for the window; the heartbeat while keyed; PTT changes and the
	// core's TX notices in the log
	//
	out->capture = G_LINK.capture;
	out->tx_available = info.tx_available;
	out->rx_latency_ms = info.audio_latency_ms;	/* the network figures (core addition 37) */
	out->rtt_ms = info.rtt_ms;
	out->packets_sent = info.packets_sent;
	out->packets_lost = info.packets_lost;
	out->tx_refused = info.tx_refused;
	out->ptt = info.ptt;
	out->ptt_remaining_s = info.ptt ? info.ptt_remaining_s : 0;
	out->tx_peak = info.tx_peak;
	snprintf(out->tx_notice, sizeof(out->tx_notice), "%s", info.tx_notice);
	if (info.ptt)
		tx_ptt_heartbeat(G_LINK.s);
	if (info.ptt != G_LINK.last_ptt)
		log_msg("%s: PTT %s", G_LINK.label, info.ptt ? "on" : "off");
	if (info.tx_notices != G_LINK.last_tx_notices && info.tx_notice[0] != '\0')
		log_msg("%s: %s", G_LINK.label, info.tx_notice);
	G_LINK.last_ptt = info.ptt;
	G_LINK.last_tx_notices = info.tx_notices;
	// A command the core refused (the rig file lacks it, out of range, busy): on the log and
	// the status bar once, as a RECALL / WRITE / CLEAR that did nothing (2026-12-12)
	if (info.ctl_rejected != G_LINK.last_ctl_rejected) {
		const int e = info.ctl_last_error;

		snprintf(G_LINK.ctl_note, sizeof(G_LINK.ctl_note), "%s: refused, %s", G_LINK.label,
			e == RIG_ERR_UNSUPPORTED ? "not in the rig file" : e == RIG_ERR_RANGE ? "out of range" :
			e == RIG_ERR_BUSY ? "busy, try again" : e == RIG_ERR_NO_CAPS ? "rig not known yet" : "error");
		log_msg("%s (error %d)", G_LINK.ctl_note, e);
		G_LINK.ctl_notes++;
		G_LINK.last_ctl_rejected = info.ctl_rejected;
	}
	snprintf(out->ctl_note, sizeof(out->ctl_note), "%s", G_LINK.ctl_note);
	out->ctl_notes = G_LINK.ctl_notes;
	if (out->connected) {
		session_get_state(G_LINK.s, &out->radio);
		// libx6100_app addition 63: the D-STAR call signs as read (read only for now), on
		// the log when they change, for a check against the rig's own screen
		// (the TX fields only: the received ones, addition 69, change with every read)
		{
			const struct radio_state *ns = &out->radio;
			const struct radio_state *os = &G_LINK.last_radio_state;

			if ((ns->dv.my_valid || ns->dv.tx_valid || ns->dv.msg_valid) && (strcmp(ns->dv.my, os->dv.my) != 0 ||
					strcmp(ns->dv.my_note, os->dv.my_note) != 0 || strcmp(ns->dv.ur, os->dv.ur) != 0 ||
					strcmp(ns->dv.r1, os->dv.r1) != 0 || strcmp(ns->dv.r2, os->dv.r2) != 0 || strcmp(ns->dv.msg, os->dv.msg) != 0))
				log_msg("%s: DV MY \"%s\" /%s UR \"%s\" R1 \"%s\" R2 \"%s\" MSG \"%s\"", G_LINK.label,
					ns->dv.my, ns->dv.my_note, ns->dv.ur, ns->dv.r1, ns->dv.r2, ns->dv.msg);
			// Addition 69: a new station heard, once
			if (ns->dv.rx_valid && ns->dv.rx_seq != os->dv.rx_seq)
				log_msg("%s: DV heard \"%s\" /%s UR \"%s\" R1 \"%s\" R2 \"%s\"", G_LINK.label,
					ns->dv.rx_call, ns->dv.rx_note, ns->dv.rx_ur, ns->dv.rx_r1, ns->dv.rx_r2);
		}
		G_LINK.last_radio_state = out->radio;
		lvl_pick_up(&out->radio);	/* SQL / RF gain per receiver, for CHANGE */
		dva_step();	/* an access repeater picked: the rest once the rig left DR */
		if (clock_mono_ms() >= G_LINK.dva_quiet_ms)
			out->dv_acc_valid = dv_access_from(&out->radio, &out->dv_acc);
		// A two-receiver rig on a one-channel RX codec: the rig mixes MAIN and SUB into
		// it, so SUB's AF and MUTE do nothing and MAIN's act on both (IC-7760,
		// 2026-11-29). Said once; a 2ch codec in Connect Set gives SUB the right channel
		if (!G_LINK.mono_noted && out->radio.rig_valid && out->radio.receivers > 1 &&
				!codec_two_channels(G_LINK.rx_codec)) {
			log_msg("%s: RX audio is one channel, MAIN and SUB mixed: SUB's AF and MUTE need a 2ch codec (Connect Set)",
				G_LINK.label);
			G_LINK.mono_noted = true;
		}
		if (G_LINK.scope_dirty && out->radio.rig_valid) {
			scope_apply();
			G_LINK.scope_dirty = false;
		}
	}

	changed = info.state != G_LINK.last_state || info.reason != G_LINK.last_reason ||
		strcmp(info.radio_name, G_LINK.last_radio) != 0;
	if (changed)
		log_msg("%s: %s%s%s", G_LINK.label, session_state_name(info.state),
			info.reason != SESSION_REASON_NONE ? " / " : "",
			info.reason != SESSION_REASON_NONE ? session_reason_name(info.reason) : "");
	if (strcmp(info.status, G_LINK.last_status) != 0 && info.status[0] != '\0')
		log_msg("%s: %s", G_LINK.label, info.status);

	G_LINK.last_state = info.state;
	G_LINK.last_reason = info.reason;
	snprintf(G_LINK.last_status, sizeof(G_LINK.last_status), "%s", info.status);
	snprintf(G_LINK.last_radio, sizeof(G_LINK.last_radio), "%s", info.radio_name);
	return changed;
}

//
// Tuning: MAIN / SUB to the core's selected / unselected receiver, from the last state
//

static const struct rig_def *rig_def_now(void);

// Core addition 45: on a band group rig (IC-9700) tuning wraps within the band as the rig
// does (2 m: 144 - 148 - 144); never a set outside it for the rig to refuse. A target
// outside the band the receiver is on comes round from its other edge; elsewhere (no
// grouped band) the target as it is
static uint64_t band_wrap(uint64_t cur, int64_t target)
{
	const struct rig_def *def = rig_def_now();
	uint64_t lo = 0;
	uint64_t hi = 0;
	int64_t span;
	int64_t off;

	if (def == NULL || !rigfile_band_span(def, cur, &lo, &hi) || hi <= lo)
		return target > 0 ? (uint64_t)target : 0;
	if (target >= (int64_t)lo && target <= (int64_t)hi)
		return (uint64_t)target;
	span = (int64_t)(hi - lo);
	off = (target - (int64_t)lo) % span;
	if (off < 0)
		off += span;
	return lo + (uint64_t)off;
}

int link_tune(int main_sub, int steps)
{
	const struct radio_rx *rx;
	uint64_t target;

	if (G_LINK.s == NULL || main_sub < 0 || main_sub > 1)
		return -1;

	// Past a band edge on a band group rig: round to the band's other end, set as a frequency
	rx = &G_LINK.last_radio_state.rx[link_rx_index(&G_LINK.last_radio_state, main_sub)];
	if (rx->freq_valid[0]) {
		target = rig_round_frequency(rx->freq_hz[0], steps, G_LINK.step_hz[main_sub]);
		if (band_wrap(rx->freq_hz[0], (int64_t)target) != target)
			return link_set_freq(main_sub, band_wrap(rx->freq_hz[0], (int64_t)target));
	}

	// The session has one step, taken when the tune is queued: this receiver's first
	session_set_step(G_LINK.s, G_LINK.step_hz[main_sub]);
	return session_tune_rx(G_LINK.s, (uint8_t)link_rx_index(&G_LINK.last_radio_state, main_sub), steps);
}

int link_set_freq(int main_sub, uint64_t hz)
{
	if (G_LINK.s == NULL || main_sub < 0 || main_sub > 1)
		return -1;
	return session_set_rx_freq(G_LINK.s, (uint8_t)link_rx_index(&G_LINK.last_radio_state, main_sub), hz);
}

int link_freq_add(int main_sub, int64_t delta_hz)
{
	const struct radio_rx *rx;
	int64_t hz;

	if (G_LINK.s == NULL || main_sub < 0 || main_sub > 1)
		return -1;
	rx = &G_LINK.last_radio_state.rx[link_rx_index(&G_LINK.last_radio_state, main_sub)];
	if (!rx->freq_valid[0])
		return -1;
	hz = (int64_t)rx->freq_hz[0] + delta_hz;
	if (hz <= 0)
		return -1;
	return link_set_freq(main_sub, band_wrap(rx->freq_hz[0], hz));	/* within the band (addition 45) */
}

void link_set_step(int main_sub, uint32_t hz)
{
	if (main_sub < 0 || main_sub > 1)
		return;
	G_LINK.step_hz[main_sub] = hz == 0 ? 1 : hz;
}

uint32_t link_get_step(int main_sub)
{
	return G_LINK.step_hz[main_sub == 1 ? 1 : 0];
}

//
// Scope
//

bool link_scope_row(int main_sub, struct radio_scope_row *out)
{
	if (G_LINK.s == NULL || main_sub < 0 || main_sub > 1)
		return false;
	return session_get_scope_row(G_LINK.s, main_sub, out);
}

int link_scope_set(int main_sub, const char *type, int value)
{
	if (G_LINK.s == NULL || main_sub < 0 || main_sub > 1)
		return -1;
	return session_set_value(G_LINK.s, type, (uint8_t)main_sub, value);
}

uint32_t link_next_span(const struct rig_def *def, uint32_t half_span_hz, int dir)
{
	uint32_t best = 0;

	for (size_t i = 0; i < def->n_spans; i++) {
		const uint32_t hz = def->spans[i].freq;

		if (dir > 0 && hz > half_span_hz && (best == 0 || hz < best))
			best = hz;
		if (dir < 0 && hz < half_span_hz && hz > best)
			best = hz;
	}
	return best;
}

int link_scope_span(int main_sub, int dir)
{
	const struct radio_value *cur;
	const struct rig_def *def;
	uint32_t hz;

	if (G_LINK.s == NULL || main_sub < 0 || main_sub > 1)
		return -1;
	def = session_rig_def(G_LINK.s);
	cur = &G_LINK.last_radio_state.rx[main_sub].scope.span_hz;
	if (def == NULL || !cur->valid)
		return -1;
	hz = link_next_span(def, (uint32_t)cur->value, dir);
	if (hz == 0)
		return -1;
	return session_set_span(G_LINK.s, (uint8_t)main_sub, hz);
}

// The next span round, wider (2026-12-06): from the widest back to the narrowest, as a
// click on RS-BA1's Grid does in the CENTER modes
int link_scope_span_round(int main_sub)
{
	const struct rig_def *def;
	uint32_t low = 0;

	if (link_scope_span(main_sub, 1) == 0)
		return 0;
	def = G_LINK.s != NULL ? session_rig_def(G_LINK.s) : NULL;
	if (def == NULL)
		return -1;
	for (size_t i = 0; i < def->n_spans; i++)
		if (low == 0 || def->spans[i].freq < low)
			low = def->spans[i].freq;
	return low != 0 ? session_set_span(G_LINK.s, (uint8_t)main_sub, low) : -1;
}

// The fixed edge (Scope Edge, 1-4) one up or down, round (2026-12-06): the FIX and
// SCROLL-F modes, where a span set does nothing
int link_scope_edge_step(int main_sub, int dir)
{
	const struct radio_value *cur;
	int n;

	if (G_LINK.s == NULL || main_sub < 0 || main_sub > 1)
		return -1;
	cur = &G_LINK.last_radio_state.rx[main_sub].scope.edge;
	n = cur->valid && cur->value >= 1 && cur->value <= 4 ? cur->value : 1;
	n = (n - 1 + (dir < 0 ? 3 : 1)) % 4 + 1;
	return link_scope_set(main_sub, "Scope Edge", n);
}

static void scope_apply(void)
{
	const int receivers = G_LINK.last_radio_state.receivers;

	// One scope rig (IC-9700): the rig's choice of MAIN / SUB kept, the window follows it
	if (G_LINK.s == NULL || receivers < 2 || link_one_scope() || (!G_LINK.scope_main && !G_LINK.scope_sub))
		return;
	if (G_LINK.scope_main && G_LINK.scope_sub) {
		session_set_value(G_LINK.s, "Scope Single/Dual", 0, 1);
	} else {
		session_set_value(G_LINK.s, "Scope Single/Dual", 0, 0);
		session_set_value(G_LINK.s, "Scope Main/Sub", 0, G_LINK.scope_sub ? 1 : 0);
	}
	log_msg("%s: scope %s", G_LINK.label, G_LINK.scope_main && G_LINK.scope_sub ? "dual" :
		(G_LINK.scope_sub ? "SUB" : "MAIN"));
}

// The rig sends its scope data only while a scope window is open (core addition 94,
// 2026-12-25): it came all the time, the windows closed too, and was thrown away
static bool scope_wanted(void)
{
	return G_LINK.scope_main || G_LINK.scope_sub;
}

void link_scope_windows(bool main_open, bool sub_open)
{
	const bool was = scope_wanted();

	G_LINK.scope_main = main_open;
	G_LINK.scope_sub = sub_open;
	G_LINK.scope_dirty = true;
	if (G_LINK.s != NULL && scope_wanted() != was) {
		session_set_scope_data(G_LINK.s, scope_wanted());
		log_msg("%s: scope data %s", G_LINK.label, scope_wanted() ? "on" : "off (no scope window)");
	}
}

//
// Controls
//

static const struct rig_def *rig_def_now(void)
{
	return G_LINK.s != NULL ? session_rig_def(G_LINK.s) : NULL;
}

static uint8_t ctl_rx(enum ctl_id id, int main_sub)
{
	return ctl_per_receiver(id) ? (uint8_t)main_sub : 0;
}

bool link_has(enum ctl_id id)
{
	const struct rig_def *def = rig_def_now();

	// RX-ANT is no rig file command: the second byte of Antenna, where the rig sends one
	if (id == CTL_RX_ANT)
		return def != NULL && rigfile_cmd(def, "Antenna") != NULL && G_LINK.last_radio_state.antenna_rx.valid;
	return def != NULL && rigfile_cmd(def, ctl_type(id)) != NULL;
}

// D-STAR on the rig in use (its file has DV TX Call): 1 yes, 0 no, -1 no rig known yet
int link_dstar(void)
{
	const struct rig_def *def = rig_def_now();

	if (def == NULL)
		return -1;
	return rigfile_cmd(def, "DV TX Call") != NULL ? 1 : 0;
}

// ANT-RX I/O OFF / A / B (16 53, IC-785x): the rig file's RX Antenna settable with Max 2;
// elsewhere (Max 1, or none) the ANT long press is RX-ANT (2026-12-12)
bool link_rx_io(void)
{
	const struct rig_def *def = rig_def_now();
	const struct rig_cmd *c = def != NULL ? rigfile_cmd(def, "RX Antenna") : NULL;

	return c != NULL && c->set && c->max >= 2;
}

int link_control_press(enum ctl_id id, int main_sub)
{
	int v;
	const struct radio_rx *rx = &G_LINK.last_radio_state.rx[link_rx_index(&G_LINK.last_radio_state, main_sub & 1)];

	if (G_LINK.s == NULL || main_sub < 0 || main_sub > 1)
		return -1;
	if (!ctl_next_at(&G_LINK.last_radio_state, rig_def_now(), id, main_sub, rx->freq_valid[0] ? rx->freq_hz[0] : 0, &v))
		return -1;
	log_msg("%s: %s%s -> %d", G_LINK.label, ctl_type(id), ctl_per_receiver(id) ? (main_sub == 0 ? " MAIN" : " SUB") : "",
		v);
	return session_set_value(G_LINK.s, ctl_type(id), ctl_rx(id, main_sub), v);
}

int link_control_set(enum ctl_id id, int main_sub, int value)
{
	if (G_LINK.s == NULL || main_sub < 0 || main_sub > 1)
		return -1;
	lvl_set(id, main_sub, value);
	return session_set_value(G_LINK.s, ctl_type(id), ctl_rx(id, main_sub), value);
}

// CHANGE (VFO Swap M/S, 07 B0, 2026-12-22): the rig exchanges frequency, mode and filter;
// SQL and RF gain as last known per receiver (lvl_pick_up, link_control_set);
// the levels stay with their receiver there, so SQL and RF gain are set crossed after it,
// and wfba2's own AF and MUTE swap too. A level not known is left as it is
int link_swap_main_sub(void)
{
	int v[2][2];
	bool have[2][2];
	int af;
	bool mute;
	int rc;

	if (G_LINK.s == NULL)
		return -1;
	memcpy(v, G_LINK.lvl, sizeof(v));
	memcpy(have, G_LINK.lvl_ok, sizeof(have));
	rc = session_send_cmd(G_LINK.s, "VFO Swap M/S");
	if (rc != 0)
		return rc;
	for (int k = 0; k < 2; k++)
		if (have[k][0] && have[k][1] && v[k][0] != v[k][1]) {
			link_control_set(C_LEVELS[k], 0, v[k][1]);
			link_control_set(C_LEVELS[k], 1, v[k][0]);
		}
	af = G_LINK.local_af[0];
	mute = G_LINK.local_mute[0];
	G_LINK.local_af[0] = G_LINK.local_af[1];
	G_LINK.local_mute[0] = G_LINK.local_mute[1];
	G_LINK.local_af[1] = af;
	G_LINK.local_mute[1] = mute;
	local_apply(0);
	local_apply(1);
	log_msg("%s: MAIN / SUB swapped: SQL %d / %d, RF gain %d / %d (-1 not known: left), AF and MUTE with them",
		G_LINK.label, have[0][0] ? v[0][0] : -1, have[0][1] ? v[0][1] : -1, have[1][0] ? v[1][0] : -1,
		have[1][1] ? v[1][1] : -1);
	return 0;
}

int link_command(const char *type)
{
	if (G_LINK.s == NULL)
		return -1;
	return session_send_cmd(G_LINK.s, type);
}

// The core's rx[] slot of MAIN / SUB (selected 0, unselected 1) and its mode
static const struct radio_rx *rx_of(int main_sub, uint8_t *slot)
{
	const int i = link_rx_index(&G_LINK.last_radio_state, main_sub);

	*slot = (uint8_t)i;
	return &G_LINK.last_radio_state.rx[i];
}

int link_mode_key(int main_sub, const char *key)
{
	const struct radio_rx *rx;
	const char *name;
	uint8_t slot;
	int num;

	if (G_LINK.s == NULL || main_sub < 0 || main_sub > 1)
		return -1;
	rx = rx_of(main_sub, &slot);
	name = ctl_mode_key(key, rx->mode[0].valid ? rx->mode[0].name : NULL, rx->freq_valid[0] ? rx->freq_hz[0] : 0);
	num = ctl_mode_num(rig_def_now(), name);
	if (num < 0)
		return -1;
	return session_set_mode(G_LINK.s, slot, num, 0, rx->mode[0].valid && rx->mode[0].filter >= 1 ? rx->mode[0].filter : 1);
}

int link_set_mode_name(int main_sub, const char *name, int data, int filter)
{
	const struct band_mode m = { true, ctl_mode_num(rig_def_now(), name), data, filter };
	const uint8_t slot = (uint8_t)link_rx_index(&G_LINK.last_radio_state, main_sub);

	if (G_LINK.s == NULL || main_sub < 0 || main_sub > 1 || m.num < 0)
		return -1;
	return session_set_mode(G_LINK.s, slot, m.num, m.data, m.filter >= 1 ? m.filter : 1);
}

int link_filter_next(int main_sub)
{
	const struct radio_rx *rx;
	uint8_t slot;

	if (G_LINK.s == NULL || main_sub < 0 || main_sub > 1)
		return -1;
	rx = rx_of(main_sub, &slot);
	if (!rx->mode[0].valid || strcmp(rx->mode[0].name, "WFM") == 0)	/* WFM: one fixed wide filter */
		return -1;
	return session_set_mode(G_LINK.s, slot, rx->mode[0].num, rx->mode[0].data, ctl_next_filter(rx->mode[0].filter));
}

// The rig file band a frequency is in, -1 none
static int band_of(const struct rig_def *def, uint64_t hz)
{
	for (size_t i = 0; def != NULL && i < def->n_bands && i < RIG_MAX_BANDS; i++) {
		if (hz >= def->bands[i].start && hz <= def->bands[i].end)
			return (int)i;
	}
	return -1;
}

// A receiver to a frequency and, when known, a mode (the mode after the frequency: the rig
// keeps its mode across a frequency set, so the band change goes first)
static int band_go(int main_sub, uint64_t hz, const struct band_mode *m)
{
	const uint8_t slot = (uint8_t)link_rx_index(&G_LINK.last_radio_state, main_sub);
	int rc;

	rc = link_set_freq(main_sub, hz);
	if (rc != 0 || m == NULL || !m->valid || m->num < 0)
		return rc;
	return session_set_mode(G_LINK.s, slot, m->num, m->data, m->filter >= 1 ? m->filter : 1);
}

// Without a band stacking register answer: where this receiver last was on the band in
// this session, else the band's default frequency in the rig's mode; airband (no register
// in the rig files, BSR 0) in AM (2026-12-19)
static int band_go_kept(int main_sub, int to, uint64_t start)
{
	const struct rig_def *def = rig_def_now();

	if (to >= 0 && G_LINK.band_hz[main_sub][to] != 0)
		return band_go(main_sub, G_LINK.band_hz[main_sub][to], &G_LINK.band_mode[main_sub][to]);
	if (def != NULL && to >= 0 && strcmp(def->bands[to].name, "Air") == 0) {
		const struct band_mode am = { ctl_mode_num(def, "AM") >= 0, ctl_mode_num(def, "AM"), 0, 1 };

		return band_go(main_sub, start, &am);
	}
	return band_go(main_sub, start, NULL);
}

int link_band_key(int main_sub, const char *key)
{
	const struct rig_def *def = rig_def_now();
	const uint64_t start = ctl_band_default(key);
	const struct radio_rx *rx;
	struct band_wait *w = &G_LINK.band_wait;
	uint8_t slot;
	int from;
	int to;
	int bsr;

	if (G_LINK.s == NULL || main_sub < 0 || main_sub > 1 || start == 0)
		return -1;
	rx = rx_of(main_sub, &slot);

	//
	// Keep where this receiver was on its band and in which mode
	//
	from = rx->freq_valid[0] ? band_of(def, rx->freq_hz[0]) : -1;
	if (from >= 0) {
		G_LINK.band_hz[main_sub][from] = rx->freq_hz[0];
		G_LINK.band_mode[main_sub][from].valid = rx->mode[0].valid && rx->mode[0].num >= 0;
		G_LINK.band_mode[main_sub][from].num = rx->mode[0].num;
		G_LINK.band_mode[main_sub][from].data = rx->mode[0].data;
		G_LINK.band_mode[main_sub][from].filter = rx->mode[0].filter;
	}
	to = band_of(def, start);
	w->active = false;

	// Core addition 45 / 47: the other receiver's band (group) on a band group rig. The
	// rig refuses a receiver there (FA, an IC-9700 trace). It transmits on MAIN, so the
	// band goes to MAIN, MAIN selected, no frequency set: from MAIN the bands exchanged
	// (VFO Swap M/S, 07 B0, the rig's CHANGE); from SUB, MAIN is on it already
	if (to >= 0 && def->bands[to].group != 0 && G_LINK.last_radio_state.receivers > 1 &&
			!G_LINK.last_radio_state.sub_off) {
		const struct radio_state *lst = &G_LINK.last_radio_state;
		const struct radio_rx *orx = &lst->rx[link_rx_index(lst, 1 - main_sub)];

		if (orx->freq_valid[0] && rigfile_band_group(def, orx->freq_hz[0]) == def->bands[to].group) {
			const bool sub_sel = lst->rx_selected.valid && lst->rx_selected.value == 1;

			if (main_sub == 0 && link_command("VFO Swap M/S") != 0)
				return -1;
			return sub_sel ? link_control_set(CTL_SELECT, 0, 0) : 0;
		}
	}

	// The band again: its default frequency, as before
	if (to < 0 || to == from)
		return band_go(main_sub, start, NULL);

	// Where this receiver was on the band in this session: back there in that mode
	// (2026-12-08). The rig's band stacking register only for a band not visited yet: the
	// IC-9700 / IC-7851 store a band in it only on their own band keys, not when a client
	// sets a frequency on another band, so 2 m came back as an old 145.575 USB in place of
	// the 144.300 USB it was left on
	if (G_LINK.band_hz[main_sub][to] != 0)
		return band_go_kept(main_sub, to, start);

	// The rig's band stacking register of the band: frequency and mode as the rig's own
	// band key recalls them (link_poll applies the answer)
	bsr = def->bands[to].bsr;
	if (bsr > 0 && session_read_band_stack(G_LINK.s, bsr) == 0) {
		w->active = true;
		w->main_sub = main_sub;
		w->band = to;
		w->bsr = bsr;
		w->start = start;
		w->seq = session_band_stack_seq(G_LINK.s);
		w->until_ms = clock_mono_ms() + C_BAND_WAIT_MS;
		return 0;
	}
	return band_go_kept(main_sub, to, start);
}

//
// A band's three stacking registers (2026-12-08, core addition 57): read for a BAND key,
// shown as the rig's BAND STACKING REGISTER screen, one picked goes there
//

int link_band_regs_read(const char *key)
{
	const struct rig_def *def = rig_def_now();
	const int b = band_of(def, ctl_band_default(key));
	int bsr;

	if (G_LINK.s == NULL || b < 0 || def->bands[b].bsr <= 0)
		return -1;
	bsr = def->bands[b].bsr;
	for (int reg = 1; reg <= 3; reg++)
		session_read_band_stack_reg(G_LINK.s, bsr, reg);
	return bsr;
}

int link_band_regs(int bsr, struct radio_band_stack out[3])
{
	int n = 0;

	if (G_LINK.s == NULL) {
		memset(out, 0, 3 * sizeof(out[0]));
		return 0;
	}
	(void)session_get_band_stack_regs(G_LINK.s, out);
	for (int i = 0; i < 3; i++) {
		if (out[i].bsr != bsr || out[i].reg != i + 1)
			out[i].valid = false;
		if (out[i].valid)
			n++;
	}
	return n;
}

int link_band_reg_go(int main_sub, const struct radio_band_stack *b)
{
	const struct band_mode m = { b->mode_num >= 0, b->mode_num, b->data, b->filter };

	int rc;

	if (G_LINK.s == NULL || !b->valid || main_sub < 0 || main_sub > 1)
		return -1;
	rc = band_go(main_sub, b->freq_hz, &m);
	// libx6100_app addition 61: its tone and duplex too, after the frequency and mode
	if (rc == 0)
		(void)session_band_stack_apply(G_LINK.s, (uint8_t)main_sub, b);
	return rc;
}

// Addition 39: the band stacking register answer for the BAND key waiting, or after
// C_BAND_WAIT_MS without one, what wfba2 kept
static void band_wait_check(void)
{
	struct band_wait *w = &G_LINK.band_wait;
	struct radio_band_stack b;
	const uint32_t seq = session_band_stack_seq(G_LINK.s);

	if (!w->active)
		return;
	if (seq != w->seq) {
		w->seq = seq;
		if (session_get_band_stack(G_LINK.s, &b) && b.bsr == w->bsr) {
			const struct band_mode m = { b.mode_num >= 0, b.mode_num, b.data, b.filter };

			w->active = false;
			band_go(w->main_sub, b.freq_hz, &m);
			return;
		}
	}
	if (clock_mono_ms() >= w->until_ms) {
		w->active = false;
		band_go_kept(w->main_sub, w->band, w->start);
	}
}

int link_rit_tune(int steps)
{
	const struct radio_value *v = &G_LINK.last_radio_state.rit_hz;
	int hz = (v->valid ? v->value : 0) + steps * 10;
	int rit = 0;
	int dtx = 0;

	// As the rig's RIT knob: only with RIT or dTX on (it changed the offset with both
	// off, 2026-11-29)
	ctl_get(&G_LINK.last_radio_state, CTL_RIT, 0, &rit);
	ctl_get(&G_LINK.last_radio_state, CTL_DTX, 0, &dtx);
	if (rit == 0 && dtx == 0)
		return -1;

	if (hz > 9990)
		hz = 9990;
	if (hz < -9990)
		hz = -9990;
	return link_control_set(CTL_RIT_HZ, 0, hz);
}

//
// TONE: Repeater Tone and Repeater TSQL of a receiver as one function. TSQL is set
// after tone off, the sets go out in order
//

int link_tone_press(int main_sub)
{
	const int func = ctl_tone_func(&G_LINK.last_radio_state, main_sub);
	const int next = ctl_tone_func_next(func < 0 ? 0 : func);
	static const char *const C_NAMES[] = { "OFF", "TONE", "TSQL" };

	if (G_LINK.s == NULL || main_sub < 0 || main_sub > 1)
		return -1;
	// TON/DSQ (IC-705, IC-9700): the rig's own Tone Squelch Type, OFF -> TONE -> TSQL -> DTCS
	if (link_has(CTL_TONE_TYPE)) {
		int type = 0;

		ctl_get(&G_LINK.last_radio_state, CTL_TONE_TYPE, main_sub, &type);
		log_msg("%s: TON/DSQ %d -> %d", G_LINK.label, type, ctl_tone_type_next(type));
		return link_control_set(CTL_TONE_TYPE, main_sub, ctl_tone_type_next(type));
	}
	log_msg("%s: TONE %s -> %s", G_LINK.label, main_sub == 0 ? "MAIN" : "SUB", C_NAMES[next]);
	if (next == 1)
		return link_control_set(CTL_TONE, main_sub, 1);
	if (link_control_set(CTL_TONE, main_sub, 0) != 0)
		return -1;
	return link_control_set(CTL_TSQL, main_sub, next == 2 ? 1 : 0);
}

int link_tone_step(enum ctl_id id, int main_sub, int steps)
{
	int tenths = 885;

	if (G_LINK.s == NULL || main_sub < 0 || main_sub > 1)
		return -1;
	if (id != CTL_TONE_FREQ && id != CTL_TSQL_FREQ)
		return -1;
	ctl_get(&G_LINK.last_radio_state, id, main_sub, &tenths);
	return link_control_set(id, main_sub, ctl_ctcss_step(tenths, steps));
}

int link_dtcs_step(int main_sub, int steps)
{
	int v = 23;

	if (G_LINK.s == NULL || main_sub < 0 || main_sub > 1)
		return -1;
	ctl_get(&G_LINK.last_radio_state, CTL_DTCS, main_sub, &v);
	return link_control_set(CTL_DTCS, main_sub, steps == 0 ? ctl_dtcs_polarity_next(v) : ctl_dtcs_step(v, steps));
}

//
// Split TX frequency and duplex offset typed in (2026-12-06)
//

// The selected receiver's slot (0 MAIN, 1 SUB) where the core keeps them apart, else 0
static uint8_t selected_slot(void)
{
	const struct radio_state *st = &G_LINK.last_radio_state;

	return st->rx_absolute && st->rx_selected.valid && st->rx_selected.value == 1 ? 1 : 0;
}

int link_split_tx(uint64_t hz)
{
	const struct radio_state *st = &G_LINK.last_radio_state;
	int split = 0;
	int rc;

	if (G_LINK.s == NULL || hz == 0)
		return -1;
	// Two receivers: TX goes to the one not selected; one receiver: VFO B
	if (st->receivers > 1)
		rc = link_set_freq(st->rx_selected.valid && st->rx_selected.value == 1 ? 0 : 1, hz);
	else
		rc = session_set_freq(G_LINK.s, 1, hz);
	if (rc == 0 && !(ctl_get(st, CTL_SPLIT, 0, &split) && split == 1))
		rc = link_control_set(CTL_SPLIT, 0, 1);
	return rc;
}

int link_dup_offset(uint64_t hz)
{
	if (G_LINK.s == NULL || hz == 0 || hz >= 100000000u)
		return -1;
	return session_set_value(G_LINK.s, "Send Freq Offset", selected_slot(), (int)hz);
}

//
// TX
//

int link_ptt(bool on)
{
	int rc;

	if (G_LINK.s == NULL)
		return -1;
	rc = tx_ptt(G_LINK.s, on ? 1 : 0);
	if (rc != 0 && on)
		log_msg("%s: PTT refused (%d)", G_LINK.label, rc);
	return rc;
}

// PTT as the session last reported it (FreeDV transmit watches it, 2026-12-24)
bool link_ptt_state(void)
{
	return G_LINK.last_ptt;
}

int link_ptt_toggle(void)
{
	struct session_info info;

	if (G_LINK.s == NULL)
		return -1;
	session_get_info(G_LINK.s, &info);
	return link_ptt(!info.ptt);
}

int link_atu_tune(void)
{
	if (G_LINK.s == NULL)
		return -1;
	return tx_tune(G_LINK.s);
}

// Addition 86: why TX is inhibited here (WFM, AIRBAND), NULL when it is not
const char *link_tx_inhibited(void)
{
	const char *why = NULL;

	if (G_LINK.s == NULL || !session_tx_inhibited(&G_LINK.last_radio_state, &why))
		return NULL;
	return why;
}

void link_set_tx_level(int percent)
{
	G_LINK.tx_level = percent < 100 ? 100 : (percent > 400 ? 400 : percent);
	if (G_LINK.s != NULL)
		tx_set_mic_gain(G_LINK.s, G_LINK.tx_level);
}

int link_get_tx_level(void)
{
	return G_LINK.tx_level;
}

// The RX gain after AF, live (the RX GAIN slider, 2026-12-12): to the session now, and kept
// for the connection (main.c saves it)
void link_set_rx_gain(unsigned int pct)
{
	G_LINK.rx_gain = pct < 100u ? 100u : pct > 1600u ? 1600u : pct;
	if (G_LINK.s != NULL)
		session_set_rx_gain(G_LINK.s, G_LINK.rx_gain);
}

unsigned int link_get_rx_gain(void)
{
	return G_LINK.rx_gain != 0 ? G_LINK.rx_gain : 100u;
}

void link_set_test_tone(bool on)
{
	G_LINK.test_tone = on;
	if (G_LINK.s != NULL)
		tx_set_test_tone(G_LINK.s, on ? 1 : 0);
}

bool link_get_test_tone(void)
{
	return G_LINK.test_tone;
}

//
// CW keyer and voice memories
//

int link_send_cw(const char *text)
{
	if (G_LINK.s == NULL || text == NULL || text[0] == '\0')
		return -1;
	log_msg("%s: CW %s", G_LINK.label, text);
	return session_send_cw(G_LINK.s, text);
}

int link_stop_cw(void)
{
	if (G_LINK.s == NULL)
		return -1;
	return session_stop_cw(G_LINK.s);
}

int link_voice(int memory)
{
	if (G_LINK.s == NULL || memory < 0 || memory > 8)
		return -1;
	if (memory == 0)
		log_msg("%s: voice stop", G_LINK.label);
	else
		log_msg("%s: voice T%d", G_LINK.label, memory);
	return session_set_value(G_LINK.s, "Voice TX Memory", 0, memory);
}

//
// Memory channels
//

bool link_memory_range(int *first, int *count)
{
	const struct rig_def *def = rig_def_now();

	if (def == NULL || def->memories <= 0 || def->n_memfmt == 0)
		return false;
	*first = def->mem_start;
	*count = def->memories;
	return true;
}

void link_memory_read_all(void)
{
	int first;
	int count;

	if (G_LINK.s == NULL || !link_memory_range(&first, &count))
		return;
	G_LINK.mem_next = first;
	G_LINK.mem_end = first + count;
	log_msg("%s: reading %d memory channels", G_LINK.label, count);
}

// From link_poll: the next few of a read-all, without filling the control queue
static void memory_read_more(void)
{
	for (int i = 0; i < C_MEM_READS_A_POLL && G_LINK.mem_next < G_LINK.mem_end; i++) {
		if (session_read_memory(G_LINK.s, G_LINK.mem_next) != 0)
			break;		/* the queue is full: next poll */
		G_LINK.mem_next++;
	}
}

int link_memory_read(int channel)
{
	return G_LINK.s != NULL ? session_read_memory(G_LINK.s, channel) : -1;
}

bool link_memory_get(int channel, struct radio_memory *out)
{
	return G_LINK.s != NULL && session_get_memory(G_LINK.s, channel, out);
}

uint32_t link_memory_seq(void)
{
	return G_LINK.s != NULL ? session_memory_seq(G_LINK.s) : 0;
}

int link_memory_select(int channel)
{
	return G_LINK.s != NULL ? session_select_memory(G_LINK.s, channel) : -1;
}

int link_memory_write(int channel)
{
	if (G_LINK.s == NULL)
		return -1;
	log_msg("%s: memory %d written", G_LINK.label, channel);
	return session_write_memory(G_LINK.s, channel);	/* the core reads it back */
}

int link_memory_recall(int channel)
{
	if (G_LINK.s == NULL)
		return -1;
	log_msg("%s: memory %d to VFO", G_LINK.label, channel);
	return session_recall_memory(G_LINK.s, channel);
}

int link_memory_clear(int channel)
{
	int rc;

	if (G_LINK.s == NULL)
		return -1;
	log_msg("%s: memory %d cleared", G_LINK.label, channel);
	rc = session_clear_memory(G_LINK.s, channel);
	if (rc == 0)
		session_read_memory(G_LINK.s, channel);
	return rc;
}

//
// Scope fixed edges
//

int link_edge_ranges(void)
{
	const struct rig_def *def = rig_def_now();

	return def != NULL ? (int)def->n_edge_ranges : 0;
}

bool link_edge_range_hz(int range, uint64_t *low, uint64_t *high)
{
	const struct rig_def *def = rig_def_now();

	return def != NULL && rigfile_edge_range_hz(def, range, low, high);
}

int link_fixed_edge_read(int range, int edge)
{
	return G_LINK.s != NULL ? session_read_fixed_edge(G_LINK.s, range, edge) : -1;
}

int link_fixed_edge_set(int range, int edge, uint64_t low_hz, uint64_t high_hz)
{
	if (G_LINK.s == NULL)
		return -1;
	log_msg("%s: fixed edge %d.%d %llu - %llu Hz", G_LINK.label, range, edge, (unsigned long long)low_hz,
		(unsigned long long)high_hz);
	return session_set_fixed_edge(G_LINK.s, range, edge, low_hz, high_hz);
}

bool link_fixed_edge_get(int range, int edge, struct radio_scope_edge *out)
{
	return G_LINK.s != NULL && session_get_fixed_edge(G_LINK.s, range, edge, out);
}

uint32_t link_fixed_edge_seq(void)
{
	return G_LINK.s != NULL ? session_fixed_edge_seq(G_LINK.s) : 0;
}

//
// Toolbar Remote: the rig on / to standby (and back: the rig keeps its LAN in standby)
//

// Power off leaves the LAN connection as well (2026-12-12), 1.5 s after the standby
// command (out and answered first): as a disconnect; Remote on needs a connect first
#define C_POWER_OFF_CLOSE_MS	1500

int link_power(bool on)
{
	if (G_LINK.s == NULL)
		return -1;
	log_msg("%s: switching the rig %s", G_LINK.label, on ? "on" : "to standby");
	{
		const int rc = session_power(G_LINK.s, on ? 1 : 0);

		if (rc == 0 && !on)
			G_LINK.close_at_ms = clock_mono_ms() + C_POWER_OFF_CLOSE_MS;
		return rc;
	}
}

// A command the rig file can read (addition 69: the DV receive reads are read only)
bool link_can_read(const char *type)
{
	const struct rig_def *def = rig_def_now();
	const struct rig_cmd *c = def != NULL ? rigfile_cmd(def, type) : NULL;

	return c != NULL && c->get;
}

bool link_has_command(const char *type)
{
	const struct rig_def *def = rig_def_now();
	const struct rig_cmd *c = def != NULL ? rigfile_cmd(def, type) : NULL;

	return c != NULL && c->set;
}

// One scope only (2026-12-03): a rig file without Scope Single/Dual (IC-9700: the scope
// shows MAIN, a SUB scope window stayed empty; single receiver rigs)
// One scope, MAIN or SUB (Scope Main/Sub), not one each: a rig file without Scope
// Single/Dual, or two receivers without Command29 (IC-9700, IC-7110: their files had
// the IC-705's Single/Dual; 2026-12-18)
bool link_def_one_scope(const struct rig_def *def)
{
	if (def == NULL)
		return false;
	return rigfile_cmd(def, "Scope Single/Dual") == NULL || (def->receivers >= 2 && !def->has_command29);
}

bool link_one_scope(void)
{
	return link_def_one_scope(rig_def_now());
}

// The receiver the one scope shows (Scope Main/Sub) on a one scope rig with two
// receivers; -1 otherwise or while not known
int link_scope_on(void)
{
	const struct radio_state *st = &G_LINK.last_radio_state;

	if (!link_one_scope() || st->receivers < 2 || !st->scope_rx.valid)
		return -1;
	return st->scope_rx.value != 0 ? 1 : 0;
}

bool link_has_power(void)
{
	const struct rig_def *def = G_LINK.s != NULL ? session_rig_def(G_LINK.s) : NULL;
	const struct rig_cmd *c = def != NULL ? rigfile_cmd(def, "Power Control") : NULL;

	return c != NULL && c->set;
}

// No attenuator where this receiver is (the rig file's AttenuatorMaxHz, 2026-12-08: the
// IC-705 has none above 4 m)
bool link_att_na(int main_sub)
{
	const struct rig_def *def = rig_def_now();
	const struct radio_rx *rx;

	if (def == NULL || def->att_max_hz == 0 || main_sub < 0 || main_sub > 1)
		return false;
	rx = &G_LINK.last_radio_state.rx[link_rx_index(&G_LINK.last_radio_state, main_sub)];
	return rx->freq_valid[0] && rx->freq_hz[0] > def->att_max_hz;
}

// GROUP down / up (libx6100_app addition 60): rigs with Memory Group (IC-705, IC-905); the
// table empties for the new group, so its channels are read again
int link_memory_group_step(int dir)
{
	int rc;

	if (G_LINK.s == NULL)
		return -1;
	rc = session_memory_group_step(G_LINK.s, dir);
	if (rc == 0) {
		log_msg("%s: memory group %s", G_LINK.label, dir < 0 ? "down" : "up");
		link_memory_read_all();
	}
	return rc;
}

int link_memory_groups(void)
{
	const struct rig_def *def = rig_def_now();

	return def != NULL ? def->mem_groups : 0;
}

int link_dv_route(enum dv_route kind, const char *target)
{
	const struct radio_state *st = &G_LINK.last_radio_state;
	struct dv_calls c;
	char gw[DV_FIELD + 1];

	if (G_LINK.s == NULL || !st->dv.tx_valid || !dv_gateway_of(st->dv.r1, gw))
		return -1;
	if (dv_route_make(kind, st->dv.r1, target, &c) != 0)
		return -2;
	log_msg("%s: DV %s: UR \"%s\" R1 \"%s\" R2 \"%s\"", G_LINK.label, dv_route_name(kind), c.ur, c.r1, c.r2);
	return session_set_dv_tx(G_LINK.s, c.ur, c.r1, c.r2);
}

#define C_DVA_WAIT_MS	400
#define C_DVA_QUIET_MS	6000

int link_dv_access(const struct dv_access *a)
{
	if (G_LINK.s == NULL || !link_has_command("DV TX Call") || ctl_mode_num(rig_def_now(), "DV") < 0)
		return -1;
	if (!dv_access_main_selected(&G_LINK.last_radio_state))
		return -2;
	G_LINK.dva = *a;
	log_msg("%s: DV access repeater %s: VFO Mode, then %" PRIu64 " Hz DUP%c %u Hz", G_LINK.label, a->rpt,
		a->freq_hz, a->duplex == 2 ? '+' : '-', (unsigned int)a->offset_hz);
	(void)session_send_cmd(G_LINK.s, "VFO Mode");	/* -1 where the rig file has none */
	G_LINK.dva_at_ms = clock_mono_ms() + C_DVA_WAIT_MS;
	G_LINK.dva_quiet_ms = G_LINK.dva_at_ms + C_DVA_QUIET_MS;
	return 0;
}

// The rest of a pick (link_poll): MAIN's frequency, DV, duplex and offset, then R1 / R2
static void dva_step(void)
{
	const struct radio_state *st = &G_LINK.last_radio_state;
	const struct dv_access *a = &G_LINK.dva;
	const uint8_t slot = (uint8_t)link_rx_index(st, 0);
	const int num = ctl_mode_num(rig_def_now(), "DV");
	struct radio_band_stack b;
	char target[DV_FIELD + 1] = "";
	enum dv_route now = DV_NONE;
	struct dv_calls c;

	if (G_LINK.s == NULL || G_LINK.dva_at_ms == 0 || clock_mono_ms() < G_LINK.dva_at_ms)
		return;
	G_LINK.dva_at_ms = 0;
	G_LINK.dva_quiet_ms = clock_mono_ms() + C_DVA_QUIET_MS;
	(void)session_set_rx_freq(G_LINK.s, slot, a->freq_hz);
	if (num >= 0)
		(void)session_set_mode(G_LINK.s, slot, num, 0, 1);	/* the VFO may hold another mode */
	memset(&b, 0, sizeof(b));
	b.valid = true;
	b.dup_valid = true;
	b.duplex = a->duplex;
	b.offset_hz = a->offset_hz;
	(void)session_band_stack_apply(G_LINK.s, slot, &b);
	if (st->dv.tx_valid)
		now = dv_route_of(st->dv.ur, st->dv.r2, target);
	if (now == DV_NONE || dv_route_make(now, a->rpt, target[0] != '\0' ? target : NULL, &c) != 0)
		if (dv_route_make(DV_LOCAL, a->rpt, NULL, &c) != 0)
			return;
	log_msg("%s: DV %s: UR \"%s\" R1 \"%s\" R2 \"%s\"", G_LINK.label, dv_route_name(now != DV_NONE ? now : DV_LOCAL),
		c.ur, c.r1, c.r2);
	(void)session_set_dv_tx(G_LINK.s, c.ur, c.r1, c.r2);
}

int link_memory_write_raw(int channel, const uint8_t *raw, size_t len)
{
	if (G_LINK.s == NULL)
		return -1;
	if (raw == NULL)
		return link_memory_clear(channel);
	log_msg("%s: memory %d written (%zu bytes as read)", G_LINK.label, channel, len);
	return session_memory_write_raw(G_LINK.s, channel, raw, len);
}

// A channel's name (2026-12-22, libx6100_app addition 83): the rest of the channel as the
// rig holds it; the core reads it back
int link_memory_name(int channel, const char *name)
{
	if (G_LINK.s == NULL || name == NULL)
		return -1;
	log_msg("%s: memory %d named \"%s\"", G_LINK.label, channel, name);
	return session_memory_name(G_LINK.s, channel, name);
}

// The name's length on this rig (its MemFormat z: 16 on the IC-705 / 7110 / 9700, 10 on
// the IC-7610 / 785x); 0 when the rig file has no name field
int link_memory_name_len(void)
{
	const struct rig_def *def = rig_def_now();

	if (def == NULL)
		return 0;
	for (size_t i = 0; i < def->n_memfmt; i++)
		if (def->memfmt[i].spec == 'z')
			return def->memfmt[i].len;
	return 0;
}

// A channel edited in place (2026-12-22, libx6100_app addition 84): frequency, mode, tone
// and name as given, the rest as the rig holds it; an empty channel made. Read back after
int link_memory_edit(int channel, const struct radio_mem_edit *e)
{
	if (G_LINK.s == NULL || e == NULL)
		return -1;
	log_msg("%s: memory %d edited: %llu Hz, mode %d, tone %d (%d / %d), name \"%s\"", G_LINK.label, channel,
		(unsigned long long)e->freq_hz, e->mode_reg, e->tone_type, e->tone_tenths, e->tsql_tenths,
		e->set_name ? e->name : "(kept)");
	return session_memory_edit(G_LINK.s, channel, e);
}
