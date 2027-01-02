// SPDX-License-Identifier: GPL-3.0-or-later
//
// wfba2 as the host of libx6100_app's C4FM receive (core addition 96, core/c4fm.h),
// 2027-01-02: the receiver's mute through the link, the speech through the playback's mix
// (audio_mix.h), the receiver's audio from rxtap, wfba2's log.
//

#pragma once

void c4fm_glue_init(void);	// once at start, before the C4FM window or settings
void c4fm_glue_pass(void);	// each main loop pass, after rxtap_pump
