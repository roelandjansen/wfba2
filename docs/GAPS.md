# wfba2 gap list

Every control in the RS-BA1 v2 screenshot (IC-7610), mapped to the IC-7610 rig file
command in `libx6100_app` and to what the core does with it today.

Checked against libx6100_app `21747a7` (2026-11-27); scope rows updated for `7efc20b` (2026-11-28).

Core column:

- **yes**: decoded into `struct radio_state` and settable.
- **single**: decoded, but stored once; RS-BA1 shows it per receiver (MAIN / SUB).
- **set only**: settable with `session_set_value` / `session_send_cmd`, not decoded, so the UI cannot show the rig's state.
- **missing**: not in the rig file, or needs new core code.

## Receiver display (per receiver)

| Control | Rig file command | Core |
|---|---|---|
| Frequency MAIN / SUB | Freq (TRX), Selected / Unselected Freq | yes (per receiver) |
| Mode (USB) | Mode (TRX) | yes (per receiver) |
| Filter FIL1-3 | Mode (TRX) filter byte | yes (per receiver) |
| BW | Filter Width | single |
| SFT | PBT Inner / Outer | single |
| ANT1 | Antenna | set only |
| P.AMP | Preamp Status | single |
| ATT-12 | Attenuator Status | single |
| NOTCH | Notch Filter, Auto Notch, Manual Notch | Auto Notch single; others set only |
| AGC-SLOW | AGC Status | yes (per receiver) |
| NB / NR | Noise Blanker / Noise Reduction | single |
| VSC | Various Squelch | set only |
| R-15k (roofing) | none | missing (display only, can be derived or left out) |
| TS-100 | Tuning Step | yes |
| RIT / dTX | RIT Frequency, RIT Status, RIT TX Status | set only |
| DUAL-W / SPLIT | VFO Dual Watch, Split/Duplex | yes |
| MEMO / GROUP | Memory Mode, Memory Contents | set only; contents need parsing |
| TBW | SSB TX Bandwidth | set only |
| TX / RX lamp | Transceiver Status | yes |

## Left column and transmit

| Control | Rig file command | Core |
|---|---|---|
| TRANSMIT | PTT (`tx_ptt`) | yes |
| TUNER / TUNE | Tuner/ATU Status, `tx_tune` | yes |
| MONI | Monitor Status, Monitor Gain | yes |
| BK-IN | Break-In Status | yes |
| IP+ | IP Plus Status | set only |
| COMP | Compressor Status / Level | status yes, level set only |
| MIC SET | Mic Gain | yes |
| RF POWER | RF Power | yes |
| CW PITCH | CW Pitch | yes |
| Meters S, Po, ALC, COMP, SWR | meters | yes |

## FILTER / NOTCH panel (per receiver)

| Control | Rig file command | Core |
|---|---|---|
| TWIN-PBT sliders, PBT-CLR | PBT Inner / Outer | single |
| NOTCH slider | Manual Notch (position) | set only |
| APF | Audio Peak Filter, APF Type Level | set only |
| TPF | Twin Peak Filter | set only |
| DIGI-SEL | DIGI-Sel Status, DIGI-SEL Shift | set only |
| TONE | Repeater Tone, Tone Frequency | set only |

## Gains (per receiver)

| Control | Rig file command | Core |
|---|---|---|
| RF GAIN | RF Gain | single |
| SQL | Squelch | single |
| AF | AF Gain | single |
| MUTE | AF Mute Status | set only |

## VFO / memory

| Control | Rig file command | Core |
|---|---|---|
| MAIN / SUB | VFO Main/Sub Band | yes |
| M=S, CHANGE | VFO Equal MS, VFO Swap M/S | set only (commands without value) |
| XFC | XFC Status | set only |
| MW, M-CLR, memory up / down | Memory Write, Memory Clear, Memory to VFO, Memory Mode | set only |
| MP-W, MP-R (memo pad) | none | missing |
| Band keys 1.8 ... 50, GENE | rig file bands; Band Stacking Reg | bands yes; stacking set only |

## Scope windows (per receiver)

| Control | Rig file command | Core |
|---|---|---|
| Spectrum / waterfall data | Scope Wave Data | yes (rows per receiver) |
| Both scopes at once | Scope Single/Dual, Scope Main/Sub, Scope Data Output | yes (addition 10); wfba2 sends single or dual to match the open windows |
| SCROLL-C / CENTER / FIX | Scope Mode | yes |
| Span / edges | Scope Span, Scope Edge, Scope Fixed Edge Freq | yes |
| HOLD, MAX HOLD CLEAR | Scope Hold | yes |
| REF level | Scope Ref | yes (settable in 0.5 dB steps, addition 10; read at start-up, addition 11) |
| VBW | Scope VBW | yes (addition 10; read at start-up, addition 11) |
| Averaging | none | done in wfba2 (OFF, 2, 3, 4), as MAX HOLD |
| ON | Scope On/Off | yes (addition 10; switched on first at start-up, addition 12) |
| Speed | Scope Speed | yes |

## Toolbar dialogs

| Dialog | Needs | Core |
|---|---|---|
| Voice | voice TX memories (CI-V 28) | missing |
| CW Keyer | Send CW; keyer memories | Send CW set only; memories missing |
| Memory | Memory Contents (MemFormat) | missing (parser) |

## Core work (upstream in libx6100_app, with tests)

| # | Work | Needed for phase |
|---|---|---|
| C1 | Per-receiver values for Command29 rigs (as `agc_rx`): S meter (polled with the receiver byte for both receivers), ATT, P.AMP, NB, NR, auto / manual notch, PBT inner / outer, filter width, RF gain, SQL, AF, AF mute, antenna, APF, TPF, DIGI-SEL, IP+ where the rig is per receiver | 4 |
| C2 | Decode into state: Antenna, IP+, DIGI-SEL (+ shift), Manual Notch (+ position), Notch Filter, APF (+ type), Twin Peak, XFC, RIT (freq, on, dTX), SSB TX Bandwidth, Compressor Level, AF Mute, Various Squelch, Memory Mode | 4 |
| C3 | Dual scope: Scope Single/Dual, Scope Data Output and On decoded and settable; VBW / RBW / centre type per receiver; REF settable. Done: libx6100_app `cde6767` (addition 10), with a test | 3 |
| C8 | REF and VBW read at start-up (REF showed after some ten seconds, VBW never). Found with fakerig. Done: libx6100_app `5148371` (addition 11), with a test | 3 |
| C9 | Sets at Immediate ahead of the start-up reads, scope switched on first (controls waited some 2.5 s after connect, scope rows came some four seconds in). Found with fakerig. Done: libx6100_app `7efc20b` (addition 12), with a test | 3 |
| C4 | Memory Contents parser (rig file MemFormat), read / write channels and groups | 6 |
| C5 | Rig file entries not in wfview's IC-7610.rig: voice TX, keyer memories; memo pad if the rig has it (scope averaging is done in wfba2) | 6 |
| C7 | Set / tune the unselected receiver (RX Frequency with the receiver byte). Done: libx6100_app `02037dc` (addition 9), with a test | 2 |
| C6 | Poll VFO Main/Sub Band (no rig file does; MAIN / SUB pressed on the rig went unnoticed and MAIN / SUB showed swapped). Found with fakerig. Done: libx6100_app `24e0a52` (master), with a test; submodule bumped | 2 |

All of these keep libx6100_app's `native` and `android-arm64` targets building.
