// SPDX-License-Identifier: GPL-3.0-or-later
//
// wfba2 as the host of the core's FreeDV RADE and FreeDV Reporter. See fdv_glue.h.
//

#include "app/fdv_glue.h"

#include <string.h>

#include "app/log.h"
#include "app/rxtap.h"
#include "core/fdv.h"
#include "core/fdv_reporter.h"
#include "core/fdv_rig.h"
#include "core/session.h"
#include "core/udp_socket.h"
#include "platform/native/audio_sdl.h"
#include "version.h"

static int host_ptt(bool on, void *ud)
{
	(void)ud;
	return link_ptt(on);
}

static bool host_ptt_state(void *ud)
{
	(void)ud;
	return link_ptt_state();
}

static void host_rx_mute(int rx, bool on, void *ud)
{
	(void)ud;
	link_set_fdv_mute(rx, on);
}

static void host_log(const char *msg, void *ud)
{
	(void)ud;
	log_msg("%s", msg);
}

// USB-D, FIL2 and the roofing filter for RADE V2 (core addition 95)
static int rig_set_mode_now(int slot, int num, int data, int filter, bool at_end)
{
	struct session *s = link_session();

	if (s == NULL)
		return -1;
	return at_end ? session_at_end_mode(s, (uint8_t)slot, num, data, filter) :
		session_set_mode(s, (uint8_t)slot, num, data, filter);
}

static int rig_set_value_now(int slot, const char *type, int value, bool at_end)
{
	struct session *s = link_session();

	if (s == NULL)
		return -1;
	return at_end ? session_at_end_value(s, type, (uint8_t)slot, value) :
		session_set_value(s, type, (uint8_t)slot, value);
}

static void rig_log(const char *msg)
{
	log_msg("%s", msg);
}

// The SDL callbacks (additions 88 / 89) to the core's
static void mix(float *stereo, size_t frames, uint32_t rate, void *ud)
{
	(void)ud;
	fdv_audio_mix(stereo, frames, rate);
}

static void capture(float *mono, size_t n, uint32_t rate, void *ud)
{
	(void)ud;
	fdv_audio_capture(mono, n, rate);
}

static void host_audio_hooks(bool on, void *ud)
{
	(void)ud;
	audio_sdl_set_mix(on ? mix : NULL, NULL);
	audio_sdl_set_capture_filter(on ? capture : NULL, NULL);
}

void fdv_glue_init(void)
{
	const struct fdv_host h = {
		.ptt = host_ptt,
		.ptt_state = host_ptt_state,
		.rx_mute = host_rx_mute,
		.audio_hooks = host_audio_hooks,
		.log = host_log,
	};
	const struct fdv_rig_host rh = { rig_set_mode_now, rig_set_value_now, rig_log };

	fdv_init(&h);
	fdv_rig_init(&rh);
	fdvr_set_software("wfba2 " WFBA2_VERSION);
	fdvr_set_log(host_log, NULL);
}

void fdv_glue_pass(const struct link_view *v)
{
	struct fdv_status fs;
	uint64_t hz = 0;
	const char *sb = "";

	fdv_get(&fs);
	if (fs.running) {
		const float *s = NULL;
		const size_t n = rxtap_get(fs.rx, &s);

		// The speech at that receiver's AF and MUTE, as its own audio would be
		fdv_feed(s, n, rxtap_rate(), link_local_mute(fs.rx) ? 0 : link_local_af(fs.rx));
	}
	{
		const struct fdv_rig_in in = { v->connected, &v->radio, link_session() != NULL ? session_rig_def(link_session()) : NULL,
			{ link_rx_index(&v->radio, 0), link_rx_index(&v->radio, 1) }, &fs, clock_mono_ms() };

		fdv_rig_pass(&in);
	}
	// FreeDV Reporter: the frequency and sideband of the receiver RADE listens on
	if (v->connected && fs.running) {
		const struct radio_state *st = &v->radio;
		const int i = link_rx_index(st, fs.rx);

		if (i >= 0 && i < RADIO_MAX_RX && st->rx[i].freq_valid[0]) {
			hz = st->rx[i].freq_hz[0];
			if (st->rx[i].mode[0].valid && strncmp(st->rx[i].mode[0].name, "USB", 3) == 0)
				sb = "USB";
			else if (st->rx[i].mode[0].valid && strncmp(st->rx[i].mode[0].name, "LSB", 3) == 0)
				sb = "LSB";
		}
	}
	fdvr_update(hz, sb);
}
