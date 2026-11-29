# wfba2 plan

wfba2 is a Linux remote control client for Icom LAN radios that looks and works
like RS-BA1 v2. It is written from scratch in C with LVGL on SDL2.

## Sources

| Name | Where | Role |
|---|---|---|
| core / app | `third_party/libx6100_app` (git submodule) | Icom LAN protocol, session, CI-V, audio, scope, rig files. Used as a library. |
| libx6100 | github.com/roelandjansen/libx6100 | Ideas only: meter ballistics, panels, multi-rig `remote.conf` (`tools/x6100_remote.c`). No code linked. |
| ref | branch `ref-wfview` (worktree `/home/user/ref-wfview`) | Stripped wfview, frozen. Reference for behaviour only. Nothing is copied from it. |
| look | RS-BA1 v2 screenshot | Layout, colours, controls. No ICOM logo, name or icons. |

Rules:

1. `ref-wfview` is never changed. When wfba2 is complete the branch can be deleted.
2. The submodule is bumped on purpose, to the latest `libx6100_app` master at that moment.
3. Anything missing in the core is added upstream in `libx6100_app` master, with tests, then the
   submodule is bumped. wfba2 never patches the submodule.
4. Changes to `libx6100_app` must keep its `native` and `android-arm64` targets building.
5. Linux only. No Windows.

## Layout

```
wfba2/
  Makefile, mk/            build: wfba2 sources + core, LVGL, Opus, ADPCM from the submodule
  src/main.c               SDL2 / LVGL start-up, event loop
  src/app/                 profiles, settings file, session lifecycle, state polling
  src/ui/                  main window, MAIN / SUB scope windows, dialogs, widgets
  src/platform/            audio (SDL2), paths
  tests/                   wfba2 unit tests (glue, mapping)
  docs/                    PLAN.md, GAPS.md
  third_party/libx6100_app
```

## Windows (as RS-BA1)

- **Main window** (about 1100 x 780): toolbar (Connect, Remote, Memory, Voice, CW Keyer,
  Scope MAIN, Scope SUB, Set Mode, Connect Set, Exit), left button column, the two-receiver
  display, band column, FILTER / NOTCH panel, mode row, RF POWER / CW PITCH, MAIN and SUB
  gain sliders, DUAL-W / SPLIT, MEMORY, MAIN / SUB / M=S / CHANGE / XFC, main dial,
  RIT / dTX / CLEAR and the RIT dial.
- **Scope MAIN** and **Scope SUB**: separate windows, status line (ATT, M / S / T, HOLD,
  SCROLL-C, receiver, grid), edges, spectrum, waterfall, bottom bar (ON, REF level, VBW,
  averaging, MAX HOLD CLEAR, SET).
- **Dialogs**: Connect Set (profiles), Memory, Voice, CW Keyer, Set Mode.

## Phases

| # | Phase | Done when |
|---|---|---|
| 0 | Repo set-up | Branch, submodule, plan and gap list committed. **Done.** |
| 1 | Skeleton | `make` builds; main window at RS-BA1 layout opens; Connect Set dialog; connect / disconnect with log output. **Done** (frequency and mode shown read-only); to be checked against a real radio. |
| 2 | RX | MAIN and SUB frequency, mode, filter; RX audio; S meter; tuning with the main dial and mouse wheel. **Done** (S meter of the selected receiver only, see GAPS C1); RX audio to be checked by ear on a real radio. |
| 3 | Scopes | Both scope windows with live data, span, REF, HOLD, centre / fixed, click to tune. **Done**: single or dual scope to match the open windows, span, REF, HOLD, speed, the four scope modes, VBW, ON, averaging and MAX HOLD (in wfba2), click and wheel to tune; ATT (phase 4) and SET (phase 6) still to come; checked against fakerig only. |
| 4 | Controls | Every control in the screenshot that the core supports after the GAPS.md core work. **Done**: the left column (for the selected receiver), the LCD tags per receiver, the FILTER / NOTCH panel and gain panels per receiver, RF POWER, CW PITCH, DUAL-W, SPLIT, MAIN / SUB, M=S, CHANGE, XFC, RIT / dTX / CLEAR and the RIT dial, the MODE and BAND keys, the S meter per receiver; core additions 13 to 15. TX keys (phase 5) and memories / dialogs (phase 6) are drawn disabled; checked against fakerig only. |
| 5 | TX | PTT, mic audio, TUNE, Po / ALC / COMP / SWR meters, the core's PTT guards. **Done**: TRANSMIT keys and unkeys, mic audio from the default capture device, TUNE, the TX meters, MIC SET (rig mic gain, LAN TX level, test tone); PTT with a 1 s heartbeat and the Connect Set time-out, refused without a microphone or when another client holds TX; checked against fakerig only. |
| 6 | Extras | Memory, Voice, CW Keyer, Set Mode dialogs; saved profiles; window positions. **Done**: CW Keyer (M1-M8 kept in the settings, SEND, STOP, key speed), Voice (T1-T8, STOP), Set Mode (the level settings), Memory (the channels, RECALL / WRITE / CLEAR, MEMO / MW / M-CLR in the main window), window positions with the open scope windows; saved connections from phase 1 (core additions 16 to 19). Still drawn disabled: MP-W / MP-R (no memo pad in the core), GENE, SET, TONE, VSC, GROUP; checked against fakerig only. |
| 7 | Scope look and SET | The scope windows as RS-BA1: colours (pink fill, yellow line, teal max hold; RS-BA1's palette for the waterfall), the header (ATT, M / S / T, speed arrows), edges as offsets in CENTER and frequencies on the axis, REF as "± 0.0 dB"; the Spectrum Scope Setting dialog (SET): General (scope during TX, max hold OFF / 10 s / ON, CENTER type display, marker position, waveform type, the three colours and Default Colors, waterfall speed, peak colour level, marker auto-hide) and Fixed Edges (four edge pairs per band range, edited); core C15, C16. **Done**: as listed in GAPS.md (core additions 20, 21); colours step through ten presets (no colour picker); checked against fakerig only. |
| 8 | Leftover keys | The keys still drawn disabled, where the rig has a command: TONE, GENE, the left column's SET; core C18, C19. **Done**: TONE (OFF / TONE / TSQL of the selected receiver in FM), the tone and TSQL frequencies in Set Mode, GENE, SET opens Set Mode (core additions 22, 23). Left disabled, no command for them: MP-W / MP-R, VSC, GROUP down / up (one group); checked against fakerig only. |
| 9 | Menus and audio devices | The menu bar works: File, View, Option, Help; the RX output and microphone can be picked (core C20). **Done**: File (Connect / Disconnect, Connect Set, Exit), View (scope windows and panels, ticked while open), Option (Audio: devices by name, kept in wfba2.conf, applied at the next connect, the default when a device is gone; MIC SET), Help (About with the wfba2 and libx6100_app commits); core addition 24; the device lists checked on SDL's dummy driver only. |
| 10 | Findings on a real IC-7851 | Fixes from the first test on a real radio. **Done**: frequencies in fixed digit cells; AF / MUTE as wfba2's own level per receiver (core addition 26); APF / TPF dim outside CW / RTTY; values changed on the rig (notch, ...) shown within seconds (core addition 25); the arc meter of libx6100_app as an option (Option > Arc meter). |
| 11 | IC-9700 SUB band | The 9700's other band on the SUB half (core C23). **Done**: the band exchange every 3 s (never in TX, each step after the rig's answer), a band change swaps at once, Option > SUB band read turns it off; tuning the unselected band is not done (select it first); checked against fakerig only. |
| 12 | One-receiver layout | Rigs with one receiver (IC-705, X6100) get RS-BA1's one-receiver window. **Done**: the body rebuilt for the rig that connects: one LCD (DUP, SPLIT), one FILTER column, SPLIT / DUP / A/B / A=B, XFC, AFC (dim, no command), SIGNALING (TONE, VSC dim), one gain panel, one dial, one Scope (R / T); the BAND keys from the rig file for every rig (4 m, 2 m, 70 cm, 23 cm), DV where the rig has it; checked against fakerig only. |

Core work from GAPS.md is done upstream in `libx6100_app` before the phase that needs it.

## Testing

- wfba2: unit tests for the glue (control to command mapping, profile file), `make test`.
- libx6100_app: every core change comes with tests in its `tests/`, `make TARGET=native test`.
- By hand against a real radio on LAN (by the user): connect, RX, scopes, controls, TX.
  Done on an IC-7851 after phase 8.
