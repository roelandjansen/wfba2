// SPDX-License-Identifier: GPL-3.0-or-later
//
// wfba2 as the host of the core's C4FM receive. See c4fm_glue.h.
//

#include "app/c4fm_glue.h"

#include "app/audio_mix.h"
#include "app/link.h"
#include "app/log.h"
#include "app/rxtap.h"
#include "core/c4fm.h"

static void host_rx_mute(int rx, bool on, void *ud)
{
	(void)ud;
	link_set_c4fm_mute(rx, on);
}

static void host_audio_hook(bool on, void *ud)
{
	(void)ud;
	audio_mix_want(AUDIO_MIX_C4FM, on);
}

static void host_log(const char *msg, void *ud)
{
	(void)ud;
	log_msg("%s", msg);
}

void c4fm_glue_init(void)
{
	const struct c4fm_host h = {
		.rx_mute = host_rx_mute,
		.audio_hook = host_audio_hook,
		.log = host_log,
	};

	c4fm_init(&h);
}

void c4fm_glue_pass(void)
{
	struct c4fm_status st;
	const float *s = NULL;
	size_t n;

	c4fm_get(&st);
	if (!st.running)
		return;
	n = rxtap_get(st.rx, &s);
	// The speech at that receiver's AF and MUTE, as its own audio would be
	c4fm_feed(s, n, rxtap_rate(), link_local_mute(st.rx) ? 0 : link_local_af(st.rx));
}
