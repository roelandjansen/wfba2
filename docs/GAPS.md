# wfba2 gap list

Every control in the RS-BA1 v2 screenshot (IC-7610), mapped to the IC-7610 rig file
command in `libx6100_app` and to what the core does with it today.

Checked against libx6100_app `8ae31f8` (2026-11-28, additions 13 to 21); the core work
since then (additions 22 to 37, up to `a1a7c13`, 2026-11-29) is in the table at the end.

Core column:

- **yes**: decoded into `struct radio_state` and settable.
- **per receiver**: as yes, and kept for each receiver in `radio_state.rx[]` (addition 13).
- **set only**: settable (`session_set_value` / `session_send_cmd`), not decoded.
- **missing**: not in the rig file, or needs new core code.

wfba2 column: **done** when the main window shows the rig's value and sets it
(checked against fakerig), **later** with the phase that brings it.

## Receiver display (per receiver)

| Control | Rig file command | Core | wfba2 |
|---|---|---|---|
| Frequency MAIN / SUB | RX Frequency, Selected / Unselected Freq | per receiver | done (a click on a digit's upper / lower half: one up / down there, as libx6100_app) |
| Mode (USB) | RX Mode, Mode Set | per receiver (the unselected one settable since addition 15) | done |
| Filter FIL1-3 | the mode's filter byte | per receiver | done |
| BW | Filter Width | per receiver | done |
| SFT | PBT Inner / Outer | per receiver | done (shown from the twin PBT) |
| ANT1 / ANT2 | Antenna (with its RX-ANT byte) | per receiver | done |
| P.AMP | Preamp Status | per receiver | done |
| ATT-12 | Attenuator Status | per receiver | done |
| NOTCH | Manual Notch, Auto Notch | per receiver | done (NOTCH / AN) |
| AGC-SLOW | AGC Status | per receiver | done |
| NB / NR | Noise Blanker / Noise Reduction | per receiver | done |
| VSC | VSC Status (16 4C, core addition 40): in IC-785x.rig, from the IC-7850/7851 CI-V manual; not in the other rig files yet | IC-785x | done: the selected receiver's, in SSB, AM and FM; dim on rigs whose file lacks it |
| R-15k (roofing) | none | missing | left out |
| TS-100 | client step | yes | done (a step per receiver in wfba2: each TS steps its own; the session step set before each tune) |
| RIT / dTX | RIT Status, RIT TX Status, RIT Frequency | yes | done |
| DUAL-W / SPLIT | VFO Dual Watch, Split/Duplex | yes | done |
| MEMO / GROUP | Memory Mode, Memory Contents | yes (additions 18, 19) | MEMO done (the channel selected from wfba2 and its name); GROUP the group the channels come from (1 on rigs without groups; IC-705 / 905 00-99, the IC-9700 its band's) |
| TBW | SSB TX Bandwidth | yes | done |
| TX / RX lamp | Transceiver Status | yes | done |

## Left column and transmit

| Control | Rig file command | Core | wfba2 |
|---|---|---|---|
| TRANSMIT | PTT (`tx_ptt`), heartbeat, time-out | yes | done (click to key / unkey) |
| TUNER | Tuner/ATU Status | yes | done |
| TUNE | `tx_tune` | yes | done |
| ANT | Antenna | per receiver | done (selected receiver) |
| MONI | Monitor Status | yes | done |
| BK-IN | Break-In Status | yes (range from the rig file; the IC-9700 file raised to 2, libx6100_app e6fc9f4) | done (OFF, BKIN, F-BKIN; OFF and BKIN where the rig file stops at 1: IC-7300, 905 and older rigs) |
| P.AMP, ATT, IP+, AGC, NB, NR | as above, IP Plus Status | per receiver | done (selected receiver) |
| COMP | Compressor Status, Compressor Level | yes | done (the level in Set Mode) |
| TBW | SSB TX Bandwidth | yes | done |
| MIC SET | Mic Gain; the LAN TX level and test tone (`tx_set_mic_gain`, `tx_set_test_tone`) | yes | done (a panel) |
| SET | menu settings | | done (opens Set Mode, as the toolbar key) |
| RF POWER | RF Power | yes | done |
| CW PITCH | CW Pitch (Hz) | yes (settable since addition 14) | done |
| Meters S | S Meter | per receiver | done |
| Meters Po, ALC, COMP, SWR | Power / ALC / Comp / SWR Meter (polled while transmitting) | yes | done (Po on the S/Po row in TX) |

## FILTER / NOTCH panel (per receiver)

| Control | Rig file command | Core | wfba2 |
|---|---|---|---|
| FILTER | the mode's filter byte | per receiver | done (FIL1 -> FIL2 -> FIL3) |
| TWIN-PBT sliders, PBT-CLR | PBT Inner / Outer | per receiver | done |
| NOTCH slider | Notch Filter (position) | yes (once: not Command29 on the IC-7610) | done (both sliders move it) |
| NOTCH | Manual Notch | per receiver | done |
| APF | Audio Peak Filter, APF Type Level | per receiver | done (on / off) |
| TPF | Twin Peak Filter | per receiver | done |
| DIGI-SEL | DIGI-Sel Status, DIGI-SEL Shift | per receiver | done (on / off) |
| TONE | Repeater Tone, Repeater TSQL, Tone Frequency, TSQL Frequency | yes (additions 22, 23) | done (the selected receiver, FM only: OFF -> TONE -> TSQL; the two tones in Set Mode, the 50 CTCSS tones; off where the rig file has no command, as the IC-785x has no tone frequencies) |

## Gains (per receiver)

| Control | Rig file command | Core | wfba2 |
|---|---|---|---|
| RF GAIN | RF Gain | per receiver | done |
| SQL | Squelch | per receiver | done |
| AF | AF Gain | per receiver | done |
| MUTE | AF Mute Status | per receiver | done |

## VFO / memory

| Control | Rig file command | Core | wfba2 |
|---|---|---|---|
| MAIN / SUB | VFO Main/Sub Band | yes | done |
| M=S, CHANGE | VFO Equal MS, VFO Swap M/S | commands without value | done |
| XFC | XFC Status | yes | done (on / off) |
| RIT dial, CLEAR | RIT Frequency | yes | done (10 Hz a step) |
| MW, M-CLR, MEMO down / up | Memory Write, Memory Clear, Memory Mode | yes (in order after the select, addition 19) | done; GROUP down / up on rigs with Memory Group (08 A0: IC-705, IC-905; addition 60), on the IC-9700 it browses the other bands' memories (addition 62), disabled on rigs without groups |
| MP-W, MP-R (memo pad) | none | missing | done in wfba2: 5 memo pads kept in wfba2.conf, MP-W writes the selected receiver's frequency and mode, MP-R recalls newest first (no CI-V command for the rig's own) |
| Band keys 1.8 ... 50 | rig file bands | yes | done (the rig's band stacking register, addition 39; without one the last frequency and mode per band in wfba2, FT8 first) |
| GENE | the rig file's Gen band | yes | done (as the band keys: 9.600 MHz first, then the last general coverage frequency) |
| F-INP | Selected / Main Freq set | yes | done (a pad as the rig's: 1 2 3 / 4 5 6 / 7 8 9 / . 0 ENT, MHz, or the keyboard; under XFC with two receivers, in SIGNALING with one) |
| Mouse wheel | none (wfba2 input) | n.a. | done: tunes over the dials and the LCD halves; steps any slider about 1 % a notch; scrolls the Memory table three rows |

## Scope windows (per receiver)

| Control | Rig file command | Core | wfba2 |
|---|---|---|---|
| Spectrum / waterfall data | Scope Wave Data | yes (rows per receiver) | done |
| Both scopes at once | Scope Single/Dual, Scope Main/Sub, Scope Data Output | yes (addition 10) | done (single or dual to match the open windows) |
| SCROLL-C / CENTER / FIX | Scope Mode | yes | done |
| Span / edges | Scope Span, Scope Edge, Scope Fixed Edge Freq | yes | done |
| HOLD, MAX HOLD CLEAR | Scope Hold | yes | done (MAX HOLD in wfba2) |
| REF level | Scope Ref | yes (additions 10, 11) | done |
| VBW | Scope VBW | yes (additions 10, 11) | done |
| Averaging | Scope Averaging (core addition 41: 1A 05 0178 IC-705, 0192 IC-9700, 0170 IC-7610, 0187 IC-785x, 0212 IC-7760, from their CI-V manuals) | yes | done: the rig's, one for both windows; wfba2 averages the rows by the same count. Without it in the rig file (X6100): wfba2's own, kept per window in wfba2.conf |
| ON | Scope On/Off | yes (additions 10, 12) | done |
| Speed | Scope Speed | yes | done |
| ATT, SET | as the main window; scope menu | | done (phase 7) |

## Scope window look and its SET dialog (phase 7)

From the RS-BA1 screenshots (Spectrum Scope (MAIN), Spectrum Scope Setting). "wfba2"
here: the setting is kept by wfba2 (in wfba2.conf), not the rig.

| Item | Rig file command | Core | wfba2 |
|---|---|---|---|
| Header: ATT OFF / ATT-n | Attenuator Status | per receiver | done (click to step) |
| Header: M / S / T (scope on MAIN, SUB, or TX) | Scope Main/Sub, Single/Dual, Transceiver Status | yes | done |
| Header: speed as arrows (one to three) | Scope Speed | yes | done (click to step) |
| Header: CENTER blue / MAIN red / SUB green, "Grid 10k/10dB" | Scope Mode | yes | done (the mode tag: click to step) |
| Edges as offsets (-50k / +50k) in CENTER, frequencies in FIX / SCROLL | | | done (click or wheel: span) |
| Axis under the waterfall: frequencies (14.00 ... 14.08) | | | done |
| REF Level "± 0.0 dB" | Scope Ref | yes | done ("+/-0.0 dB": the fonts have no plus-minus; wheel or click) |
| SET: Scope during TX (CENTER type) ON / OFF | Scope During TX (27 1B) | yes (addition 20) | done |
| SET: Max Hold OFF / 10 s Hold / ON | | | done (MAX HOLD CLEAR clears) |
| SET: CENTER Type Display (filter centre, carrier point, carrier point abs. freq.) | Scope Center Type | yes (addition 10; read at start-up, addition 21) | done |
| SET: Marker Position (FIX / SCROLL): filter centre / carrier point | | | done |
| SET: Waveform Type: Fill, Line, Fill+Line | | | done |
| SET: Waveform colours (current, line, max hold), Default Colors | | | done (RS-BA1's pink / yellow / teal; a click steps through ten colours, no colour picker) |
| SET: Waterfall Speed (Slow / Mid / Fast) | | | done (a line every fourth / second / row) |
| SET: Waterfall Peak Color Level (Grid 1-10) | | | done (RS-BA1's navy to cyan palette) |
| SET: Waterfall Marker Auto-hide ON / OFF | | | done (OFF: a marker line in the waterfall) |
| SET, Fixed Edges: per band range, four low / high edge pairs, edited | Scope Fixed Edge Freq (27 1E), Scope Edge (27 16) | yes (addition 20) | done (read from the rig, a row picked, low / high typed in MHz) |

## Toolbar dialogs

| Dialog | Needs | Core | wfba2 |
|---|---|---|---|
| Voice | voice TX memories (28 00) | yes (addition 16: a libx6100_app rig file entry for the IC-7610, 785x, 7760) | done (T1-T8, STOP) |
| CW Keyer | Send CW; keyer memories | Send CW yes (addition 16); the memories are kept by wfba2 | done (M1-M8, SEND, STOP, key speed) |
| Set Mode | NR / NB / APF levels, DIGI-SEL shift, filter shape (per receiver); Compressor Level, Monitor Gain, Vox / Anti-Vox Gain | yes (VOX levels since addition 17) | done (a panel) |
| Memory | Memory Contents (MemFormat), Memory Mode, Memory Write / to VFO / Clear | yes (additions 18, 19) | done (the channels in a table; READ ALL, RECALL, WRITE, CLEAR; move, insert, delete and WRITE BACK with every field as read, addition 68) |

## Core work (upstream in libx6100_app, with tests)

| # | Work | Phase | Status |
|---|---|---|---|
| C6 | Poll VFO Main/Sub Band (MAIN / SUB pressed on the rig went unnoticed, MAIN / SUB showed swapped). Found with fakerig | 2 | done, `24e0a52` (addition 8) |
| C7 | Set / tune the unselected receiver (RX Frequency with the receiver byte) | 2 | done, `02037dc` (addition 9) |
| C3 | Dual scope: Single/Dual, Data Output and On decoded and settable; VBW / RBW / centre type per receiver; REF settable | 3 | done, `cde6767` (addition 10) |
| C8 | REF and VBW read at start-up (REF showed after some ten seconds, VBW never). Found with fakerig | 3 | done, `5148371` (addition 11) |
| C9 | Sets ahead of the start-up reads, scope switched on first (controls waited some 2.5 s after connect, the scope came some four seconds in). Found with fakerig | 3 | done, `7efc20b` (addition 12) |
| C1 | Command29 commands sent with 29 and the receiver (they never were: every SUB read and set went to the selected receiver); each receiver's own values and S meter in `radio_state.rx[]`; read-back right after a set | 4 | done, `56f8820` (addition 13) |
| C2 | Decoded and settable: Antenna, RX Antenna, IP+, DIGI-SEL (+ shift), Manual Notch, Notch Filter, APF (+ level), Twin Peak, Filter Shape, XFC, RIT (Hz, on, dTX), SSB TX Bandwidth, Compressor Level, AF Mute, Various Squelch; unpolled values read once at start-up | 4 | done, `56f8820` (addition 13) |
| C10 | CW Pitch (Hz) and Key Speed (WPM) settable (refused before) | 4 | done, `17060ae` (addition 14) |
| C11 | The unselected receiver's mode through RX Mode on rigs without Unselected Mode (IC-7610, 7760, 785x: SUB's mode could not be set). Found with fakerig | 4 | done, `465e54a` (addition 15) |
| C4 | Memory Contents parsed with the rig file's MemFormat; channels read and selected | 6 | done, `98e1de9` (addition 18) |
| C14 | Memory Write / to VFO / Clear queued after their select, in order (session_send_cmd went past the queue; a later select took the place of an earlier one) | 6 | done, `f6e3946` (addition 19) |
| C12 | CW text (Send CW, 30 characters a frame, stop) and the voice TX memories (a Voice TX Memory rig file entry: 28 00) | 6 | done, `a1f90da` (addition 16) |
| C13 | Vox Gain and Anti-Vox Gain decoded and settable, read at start-up with Monitor Gain | 6 | done, `7467c38` (addition 17) |
| C15 | Scope During TX (27 1B) decoded and settable, read at start-up | 7 | done, `93661be` (addition 20) |
| C16 | Scope Fixed Edge Freq (27 1E: range, edge, low, high) read and set; the edge ranges from the rig file's band Range | 7 | done, `93661be` (addition 20) |
| C17 | Scope Center Type read at start-up (it showed unknown until set) | 7 | done, `8ae31f8` (addition 21) |
| C18 | Repeater Tone, Repeater TSQL and Tone Frequency per receiver (decoded, settable, read at start-up) | 8 | done, `c21229f` (addition 22) |
| C19 | TSQL Frequency per receiver | 8 | done, `609b5de` (addition 23) |
| C20 | SDL playback and capture devices by name, listed, with a fall-back to the default (native target) | 9 | done, `062502c` (addition 24) |
| C21 | The values no rig file polls read again on idle ticks (a notch switched on the rig never showed) | 10 | done, `eb1e54c` (addition 25) |
| C22 | A level per receiver in the RX audio (AF / MUTE are wfba2's own) | 10 | done, `0abe5ab` (addition 26) |
| C23 | IC-9700: the other band read by a band exchange (no Command29: only the selected band answers) | 11 | done, `d52d0e5` (addition 27) |
| C24 | No link lost for RX audio that never came (wfserver on an X6100 without audio) | 12 | done, `00c5b88` (addition 28) |
| C25 | Tone Squelch Type and DTCS code / polarity (IC-705, IC-9700: TON/DSQ) | 12 | done, `44509ba` (addition 29) |
| C26 | Vd read; a 10 W portable on its battery (under 10 V) shown at 5 W | 13 | done, `fcc9ea1` (addition 30) |
| C27 | A CI-V trace (`--trace`) | 13 | done, `650c019` (addition 31) |
| C28 | The band exchange checks that the rig changed bands, and gives up if it did not (an IC-9700 trace) | 13 | done, `9c70bf7` (addition 32) |
| C29 | The S meter of both receivers on a Command29 rig (the IC-785x file polls MAIN's only; a 7851 trace) | 13 | done, `44b05e0` (addition 33) |
| C30 | Command29 rigs: 25 / 26 with 00 / 01 are MAIN / SUB, not selected / other (`rx_absolute`; MAIN and SUB showed swapped on a 7851 with SUB selected) | 13 | done, `5b86b96` (addition 34) |
| C31 | IC-9700: 25 / 26 are the MAIN band's whichever band is selected; SUB read with Freq Get / Mode Get (03 / 04), straight while SUB is selected; set with Freq Set while selected (a 9700 trace) | 13 | done, `8a2dda8` (addition 35) |
| C32 | RX audio tap per receiver (before AF and MUTE) and the CW decoder of x6100_trx (`cw_decode`) | 14 | done, `0e2750e` (addition 36) |
| C33 | Ping round trip and packet loss in `session_info` (wfview's rtt / loss) | 14 | done, `a1a7c13` (addition 37) |
| C34 | After a remote power off the rig layer starts afresh (standby, then on again) | 14 | done, `f766d1e` (addition 38) |
| C35 | Band stacking register read and decoded (frequency, mode, filter, data), for the BAND keys | 14 | done, `c025fa1` (addition 39) |
| C36 | VSC Status (16 4C) per receiver, in IC-785x.rig from the 7850/7851 CI-V manual | 14 | done, `a67e7f9` (addition 40) |
| C37 | The rig's scope Averaging in the five rig files, each rig's 1A 05 number from its CI-V manual | 14 | done, `078b886` (addition 41) |
| C38 | AGC and the filter read again for a receiver whose mode changed (the rig keeps them per mode); AGC of each receiver at start-up and in the slow poll | 14 | done, `30eb3cd` (addition 42) |
| C39 | Command29 rigs: receiver values a rig file polls for MAIN only polled for SUB too (IC-785x: P.AMP, ATT, AGC, ANT, RF Gain); Mic Gain and the tuner read (never were) | 14 | done, `3eef453` (addition 43) |
| C40 | The duplex offset (0C) read; duplex told from split (DUP- / DUP+ not shown as SPLIT) | 14+ | done, `8f8a833` (addition 44) |
| C41 | IC-9700 band groups: MAIN and SUB never on one band; dual watch off is MAIN alone (SUB not read); the offset by band | 14+ | done, `7731f2a`, `e2d0975` (addition 45) |
| C42 | IC-9700: duplex TX is MAIN's (the TX band); the TX frequency while keyed from MAIN and its offset | 14+ | done, `b999010` (addition 46) |
| C43 | IC-9700: a band key for the other receiver's band exchanges the bands, MAIN (the TX band) onto it, as the rig's CHANGE | 14+ | done, `10c0340` (addition 47) |
| C44 | IC-9700 satellite mode (16 5A) polled and switched off (25 / 26 / 07 01 / 0C answer FA while it is on) | 14+ | done, `e622d47` (addition 48) |
| C45 | IC-9700: SUB read from its band stacking register (1A 01 band 01) with no band selected (the display no longer flashes every few seconds) | 14+ | done, `05666f4` (addition 49) |
| C46 | IC-9700: receiver settings (ATT, P.AMP, AGC, ...) per receiver, set with the receiver selected first (the rig has no receiver byte) | 14+ | done, `92d7106` (addition 50) |
| C47 | IC-9700: a SUB read answered after SUB changed band dropped (the rig refuses one band on both receivers; a stale answer showed it) | 14+ | done, `92d7106` (addition 51) |
| C48 | PTT released at a high SWR; the IC-9700 S meter kept while SUB is selected | 14+ | done, `78d62d3` (addition 52) |
| C49 | DATA1 MOD to LAN as well as DATA OFF MOD, both put back at the disconnect; the IC-705's WLAN input | 14+ | done, `6631f3b` (addition 53) |
| C50 | Memory reads with the group byte (1A 00 group channel; the IC-705 and IC-9700 read nothing without it) | 14+ | done, `e4e9655` (addition 54) |
| C51 | The duplex offset set (0D, three BCD bytes, the 100 Hz digit first) | 14+ | done, `3bbf5a1` (addition 55) |
| C52 | The filter width read again once the mode is known and on a filter change (the AM passband showed the narrow SSB one until a poll) | 14+ | done, `ee794fa` (addition 56) |
| C53 | Band stacking registers 1-3 read one by one (the BAND key long press lists them) | 14+ | done, `9b406fd` (addition 57) |
| C54 | The service block 1A D0-E7 never sent (All Reset, the MAC address write, the calibration record), whatever a rig file says; IC-9700.rig notes on what not to use | 14+ | done, `597c913` (addition 58) |
| C55 | A rig that refuses (FA) what it always answers told from the refusals (IC-9700 DV gateway terminal / access point mode, the ID query too); the recurring Scope On/Off held meanwhile; shown in the status bar | 14+ | done, `e15b6a7`, `710e45e` (addition 59) |
| C56 | Memory group down / up (Memory Group, 08 A0, set only) on the IC-705 / 905, the channels read from the group; refusals not counted while keyed (addition 59) | 14+ | done, `2bedcb3` (addition 60), `ff783f1` |
| C57 | A band stacking register decoded by the rig file's MemFormat (tone mode, tone, TSQL; IC-9700 / 705 / 905 also duplex and offset, and their own data byte); a register picked from the list sets them | 14+ | done, `ae46bab`, `76e4a4a` (addition 61) |
| C58 | D-STAR: MY / UR / R1 / R2 / TX message read (1F 00-02), routes built from the rig's R1 (core/dv.c) and UR / R1 / R2 set; the D-STAR window | 14+ | done, `d5a84af`, `066a37f` (additions 63, 64) |
| C60 | D-STAR received: the caller, its note, UR / R1 / R2, the message and the RX status read (20 00-02 with 02; with 01, the write form, the IC-9700 refused them) while in DV; the RECEIVED panel of the D-STAR window | 14+ | done, `f366e39`, `edfc16a` (addition 69); layout as Icom's CI-V reference (IC-7110) and the IC-9700 have it (02, two header flag bytes, caller, note, called, R1, R2; status bits; FF nothing heard), `9d0d0ed`, `d8dc693` |
| C61 | D-STAR received GPS / D-PRS: the position (20 03 with 02) and GPS message (20 04 with 02) read in DV; locator, position, altitude, course / speed, time in the RECEIVED panel | 14+ | done, `1f68825` (addition 70); GPS message seen (call + FF), the position read (20 03 02 00) refused with FA so far: no D-PRS station heard yet; the 00 was the fault: read with 02 alone since 2026-12-16 (`d6a167a`), a D-PRS caller (PJ4NX) then seen with position and distance (x6100_trx, IC-9700) |
| C62 | Distance and bearing to a D-PRS position: the rig's own position (GPS Position 23 00) read in DV, or my_locator in wfba2.conf | 14+ | done, `00f64eb` (addition 71); the IC-9700's own position confirmed (trace 2026-12-12) |
| C63 | D-STAR caller card: a caller heard while connected shown over the LCD for 10 s after its call (call, message, position, distance, TX route, R1 / UR), as the IC-9700's RX pop-up; core/dv_card.c shared with the app and x6100_trx | 14+ | done (addition 78); live on the fakerig (Xvfb), not yet on the radio |
| C64 | D-STAR access repeaters: each repeater the rig sits on (MAIN in DV, R1 with module, DUP- / DUP+ and offset) learned with its frequency and shift; R1 RPT / USE in the D-STAR window takes the rig there (07, frequency, DV, duplex / offset, R1 / R2, route kept); MAIN selected only; core/dv_access.c shared with the app and x6100_trx | 14+ | done (addition 79); fakerig end-to-end test (learn, SUB refused, pick), not yet on the radio |
| C59 | Memory Contents written back as read (raw bytes with a new channel number; an empty channel cleared), for the memory editor | 14+ | done, `235668c` (addition 68) |
| C5 | Rig file entries not in wfview's IC-7610.rig: voice TX done (C12); keyer memories are kept by wfba2; memo pad if the rig has it | 6 | voice done; memo pad: no CI-V command, left out |

All of these are shared C and build for libx6100_app's `native` target; the `android-arm64`
build is not checked here (no NDK in the build environment).
