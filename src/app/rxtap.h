// SPDX-License-Identifier: GPL-3.0-or-later
//
// The received audio of MAIN and SUB (libx6100_app addition 36: before AF and MUTE) for
// more than one reader. The session's tap has one reader: the CW decoder took all of it.
// Read once a main loop pass here, the CW decoder and the audio scope both get that
// pass's samples.
// The TX audio too (libx6100_app addition 66): while keyed as it goes to the rig, while not
// the mic with its gain.
//

#pragma once

#include <stddef.h>
#include <stdint.h>

#include "core/session.h"

#define RXTAP_MAX	16384		/* samples a receiver a pass; more are dropped */
#define RXTAP_TX	2		/* the TX audio (libx6100_app addition 66): as it goes to the rig */
#define RXTAP_SOURCES	3		/* MAIN, SUB, TX */

void rxtap_pump(struct session *s);		/* NULL: nothing this pass */
size_t rxtap_get(int src, const float **out);	/* this pass's samples of 0 MAIN / 1 SUB / RXTAP_TX */
uint32_t rxtap_rate(void);			/* 0: no RX audio */
uint32_t rxtap_tx_rate(void);			/* the TX audio's (the capture rate), 0: none */
