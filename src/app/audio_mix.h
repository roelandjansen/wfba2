// SPDX-License-Identifier: GPL-3.0-or-later
//
// Decoded speech into the playback (2027-01-02): SDL's output has one mix hook (libx6100_app
// addition 88), FreeDV and C4FM both have speech for it, perhaps at the same time. In while
// either wants it.
//

#pragma once

#include <stdbool.h>

enum audio_mix_who {
	AUDIO_MIX_FDV,
	AUDIO_MIX_C4FM,
	AUDIO_MIX_COUNT
};

void audio_mix_want(enum audio_mix_who who, bool on);
