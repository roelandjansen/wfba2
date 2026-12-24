// SPDX-License-Identifier: GPL-3.0-or-later
//
// wfba2 as the host of libx6100_app's FreeDV RADE (core addition 91, core/fdv.h) and
// FreeDV Reporter (addition 92, core/fdv_reporter.h), 2026-12-24: PTT and the receiver's
// mute through the link, the speech and the modem through the SDL audio hooks (additions
// 88 / 89), the receiver's audio from rxtap, wfba2's log.
//

#pragma once

#include "app/link.h"

void fdv_glue_init(void);			// once at start, before the FreeDV window or settings
void fdv_glue_pass(const struct link_view *v);	// each main loop pass, after rxtap_pump
