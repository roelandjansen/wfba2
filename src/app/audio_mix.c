// SPDX-License-Identifier: GPL-3.0-or-later
//
// Decoded speech into the playback. See audio_mix.h.
//

#include "app/audio_mix.h"

#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>

#include "core/c4fm.h"
#include "core/fdv.h"
#include "platform/native/audio_sdl.h"

static atomic_bool G_WANT[AUDIO_MIX_COUNT];

// SDL's audio thread
static void mix(float *stereo, size_t frames, uint32_t rate, void *ud)
{
	(void)ud;
	if (atomic_load(&G_WANT[AUDIO_MIX_FDV]))
		fdv_audio_mix(stereo, frames, rate);
	if (atomic_load(&G_WANT[AUDIO_MIX_C4FM]))
		c4fm_audio_mix(stereo, frames, rate);
}

void audio_mix_want(enum audio_mix_who who, bool on)
{
	bool any = false;

	atomic_store(&G_WANT[who], on);
	for (int i = 0; i < AUDIO_MIX_COUNT; i++)
		any = any || atomic_load(&G_WANT[i]);
	audio_sdl_set_mix(any ? mix : NULL, NULL);
}
