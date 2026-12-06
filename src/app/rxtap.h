// SPDX-License-Identifier: GPL-3.0-or-later
//
// The received audio of MAIN and SUB (libx6100_app addition 36: before AF and MUTE) for
// more than one reader. The session's tap has one reader: the CW decoder took all of it.
// Read once a main loop pass here, the CW decoder and the audio scope both get that
// pass's samples.
//

#pragma once

#include <stddef.h>
#include <stdint.h>

#include "core/session.h"

#define RXTAP_MAX	16384		/* samples a receiver a pass; more are dropped */

void rxtap_pump(struct session *s);		/* NULL: nothing this pass */
size_t rxtap_get(int rx, const float **out);	/* this pass's samples of 0 MAIN / 1 SUB */
uint32_t rxtap_rate(void);			/* 0: no RX audio */
