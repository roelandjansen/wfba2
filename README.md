# wfba2

A Linux remote control client for Icom LAN radios that looks and works like RS-BA1 v2.
Written in C with LVGL on SDL2. Not affiliated with Icom.

The radio protocol, audio and scope handling come from
[libx6100_app](https://github.com/roelandjansen/libx6100_app), included as a git
submodule. That code builds on wfview's protocol work
([wfview](https://github.com/wf-group/wfview), copyright Elliott H. Liggett (W6EL) and
Phil Taylor (M0VSE), GPLv3).

![wfba2 on an IC-7760: the main window with the arc meters, both scope windows and the CW decoder](docs/wfba2-ic7760.png)

*wfba2 on an IC-7760: MAIN in CW with the arc meters, the MAIN scope (FIX) and the SUB
scope (SCROLL-F), and the CW decoder reading MAIN.*

Releases for Linux on Intel / AMD: [Releases](https://github.com/roelandjansen/wfba2/releases), with the
[quick install guide](docs/quick-install.md).

![wfba2 on an IC-9700 in DV: the main window, the MAIN scope, the audio scope on TX and the D-STAR window](docs/wfba2-ic9700.png)

*wfba2 on an IC-9700 on a 2560x1440 display: MAIN in DV on 70 cm with DUP-, the MAIN scope
(CENTER), the audio scope showing the TX audio, and the D-STAR window with an echo test
via the local repeater's gateway.*

## Status

All of `docs/PLAN.md`: the main window with its receiver controls and TX, the Connect
Set dialog, RX audio, S meters and tuning, both scope windows with their SET dialog, the
menus, the Memory, Voice, CW Keyer and Set Mode panels, and since then a CW decoder
window, the arc meters, resizable windows, the one-receiver layout, a clock and the
network figures in the status bar, Remote (the rig from standby on and back), BAND keys
on the rig's band stacking registers, a tuning step per receiver and tuning by a click on
a frequency digit, and memo pads kept by wfba2 (MP-W / MP-R). A few keys stay disabled
because the rig has no command for them (VSC where the rig file lacks it, so far all but
the IC-785x). GROUP down / up steps the memory groups 00-99 on the IC-705 and IC-905 and
browses the other bands' memories on the IC-9700 (a channel picked there takes its band
first); it stays disabled on rigs without groups.
TPF and APF are dim outside RTTY and CW, VSC outside SSB, AM and FM,
as on the rig. **OVF** on the LCD (right of VSC, 2026-12-24) lights red in the active
receiver's half when the rig reports its ADC overflowing, and stays lit 2 s after the last
read that had it: the rig is asked about twice a second, a snapshot each time, so a
lasting overload shows steadily and a single peak caught does not flicker; a short peak
between reads is not seen. The cue for ATT, P.AMP off or less RF GAIN. Not while
transmitting.

Every feature is checked against fakerig (`make test`, and by hand). On the radios
(2026-12-01):

| Rig | Receivers | Confirmed on the radio | Still to try on the radio |
|---|---|---|---|
| IC-7850 / IC-7851 | MAIN + SUB (Command29) | MAIN and SUB as on the rig with either selected, both S meters, the dials, the scopes, Remote: standby and on | VSC (16 4C, from its CI-V manual), the latest changes (below) |
| IC-7760 | MAIN + SUB (Command29) | as the 7851, with Dual Watch, SUB's audio on the right channel (2ch codec) and the CW decoder (the picture above) | Remote, the latest changes (below) |
| IC-9700 | two bands, no Command29 | MAIN, 23 cm (four-digit MHz), DUP- / DUP+ with the duplex TX frequency while keyed, CHANGE (MAIN and SUB bands exchanged) | the SUB band read (03 / 04 while selected; while not, once by selecting SUB at connect, then quietly from its band stacking register, addition 49): confirmed on the rig; the latest changes (below) |
| IC-705 | one | the one-receiver layout, BAND keys keeping each band's mode (band stacking register) | the latest changes (below) |
| IC-7110 | two receivers, one scope, no Command29 | over its Wi-Fi: RX and TX audio, both receivers, the scope, FreeDV RADE | the latest changes (below) |
| X6100 (x6100_trx / wfserver) | one | main functions | the 100 kHz spans and 5 W on its battery: need x6100_trx rebuilt |

The latest changes, checked against fakerig: a click on a frequency digit, the tuning step
per receiver and the memo pads (MP-W / MP-R) are wfba2's and send nothing new to the rig
(a click or MP-R sets a frequency and mode as the dials and MODE keys do). VSC (IC-7851)
and the scope's Averaging (the rig's own setting, every rig but the X6100) are new
commands to the rig, each from the rig's CI-V manual.

See `docs/GAPS.md` for every control against the core, and the core work done for it
(libx6100_app additions 6 to 43).

## Rigs

- **RX audio**: pick a **2ch** RX codec in Connect Set (PCM16 2ch or Opus 2ch) on a rig
  with two receivers: MAIN comes on the left, SUB on the right, each with its own AF,
  MUTE, CW decoder and level. On a 1ch codec the rig mixes both into one channel; wfba2
  says so in the status bar when it connects.
- **Two receivers with Command29** (IC-7610, IC-785x, IC-7760): every receiver value is
  read and set per receiver. MAIN stays on the left and SUB on the right whichever is
  selected; MAIN / SUB only move the highlight, as on the rig. Both S meters are polled
  (the IC-785x rig file polls MAIN's only).
- **IC-9700** (two bands, no Command29): the rig answers frequency and mode commands
  (25 / 26) for the MAIN band only. While SUB is selected its frequency and mode are read
  straight (03 / 04). While MAIN is selected SUB is read once at connect by selecting it a
  moment (its band is not known before), then every second from its band's stacking
  register (1A 01 band 01: SUB's frequency and mode as they are, libx6100_app addition
  49), which selects no band and does not change the rig's display; never in TX.
  **Option > SUB band read** turns both off (SUB is then not read while MAIN is selected).
  If the rig does not change bands at the first read it is given up for the connection
  and SUB shows dashes rather than a wrong frequency. SUB is not read from the rig's
  broadcasts: the rig broadcasts changes on the selected band only, so SUB tuned on the
  front panel while MAIN is selected would never show. SUB is tuned from wfba2 while it is
  selected. DUP- / DUP+ show as such, not as SPLIT; while transmitting with
  duplex the frequency shows the TX side, the receiver's minus / plus the duplex offset
  read from the rig (430.075 with DUP+ 1.6 MHz: 431.675), as the rig's own display.
  MAIN and SUB are never on one band (the rig refuses it): a BAND key for the band the
  other receiver is on makes that receiver the active one, as on the rig, and tuning
  past a band edge comes round from its other edge (144 - 148 - 144). With dual watch
  off the 9700 is MAIN alone: SUB shows off and is not read. In a DV gateway mode the 9700
  refuses commands it otherwise always answers (the scope, RF power, the noise blanker,
  ...; in access point mode every command, the ID query too): the status bar says
  `IC-9700 refuses commands (DV terminal mode?)` or `... refuses all commands (DV access
  point?)` (libx6100_app addition 59; no CI-V read shows the gateway mode itself), and
  the scope is not asked for again and again meanwhile.
- **IC-7110** (two receivers, no Command29, one scope): as the IC-9700, but SUB is read
  by selecting it a moment every 15 s, not every second from its band stacking register
  (unknown there): each read gave a burst of scope data and an audio dropout over the
  rig's Wi-Fi (libx6100_app, 2026-12-19). Over its Wi-Fi set **Audio latency** to 300 ms
  in Connect Set (150 gave dropouts, 300 is smooth).
- **One receiver** (IC-705, X6100): the one-receiver layout (below).
- **X6100** through x6100_trx (libx6100): scope spans +-50 / 25 / 12.5 / 6.25 / 3 /
  1.5 kHz (the 100 kHz IQ, as the stock FFT SPAN), and on its battery 5 W at most, shown
  as such (PWR and the meter scale follow the supply voltage).

## Building

Requirements: GNU make, a C11 compiler, the SDL2 development package
(`libsdl2-dev` / `SDL2-devel`).

```
git clone --recurse-submodules https://github.com/roelandjansen/wfba2
cd wfba2
make
make test
```

`make DEBUG=1` builds with AddressSanitizer and UBSan in `build/debug/`.

FreeDV receive (2026-12-24) needs RADE: the first `make` fetches rade_c 2.0.0
(github.com/freedv/rade_c, BSD 2-clause, checked against its SHA-256) and builds it with
cmake under `build/rade` (libx6100_app's `tools/rade-build.sh`, once; `make clean` leaves
it). The receiver, the transmitter and FreeDV Reporter are libx6100_app additions 91 / 92;
wfba2 is their host (`src/app/fdv_glue.c`) and draws their window. rade_c's
build fetches Opus 1.6.1 from downloads.xiph.org (which may redirect to a mirror such as
ftp.osuosl.org; checked against its SHA-256), with the vocoders. Its static archives go into
the program, and that Opus serves the LAN audio too (the core's copy, 1.5.2, is then left
out). RADE's neural network weights are built in: the program grows from about 1.6 MB to
27.6 MB stripped. `make RADE=0` builds without it, small, with the FreeDV window saying so.
The call sign text (FreeDV's reliable text, LDPC coded) comes from freedv-backend (BSD
2-clause): v2.0.0's rade_text for V2, v1.0.1's for V1, both fetched from GitHub (SHA-256 checked)
and compiled unchanged into `librade_text.a` (C++20; V1's names given `_v1`, the two share them).
Needs cmake, a C++20 compiler and network access for that first build. `FDV_DUMP=file` writes the decoded
speech to a file as well (raw, 16-bit, 16 kHz), for checking a receive.

C4FM receive (2027-01-02) needs mbelib for its speech: the first `make` fetches it
(github.com/szechyjs/mbelib, ISC, a fixed commit, checked against its SHA-256) and builds it
under `build/mbe` (libx6100_app's `tools/mbe-build.sh`, once; 130 kB). `make MBE=0` builds
without it: call signs, modes and the heard list, no speech. The codecs it decodes (AMBE+2,
IMBE) may be patented in some countries: for a program given to others, `MBE=0` leaves them
out. The receiver is libx6100_app addition 96; wfba2 is its host (`src/app/c4fm_glue.c`).

`make dist` packs `build/release/dist/wfba2-<version>-linux-<arch>.tar.gz`: the program
(stripped, 2026-12-23; `build/release/wfba2` keeps its debug information),
the rig files it reads (`share/wfba2/rigs`, found next to the program) and the
licences. Unpack it anywhere and run `bin/wfba2`; it needs SDL2 on the system.

`make deploy` tests that archive on this machine in one step: `make dist`, unpacked into
`~/wfba2` (`DEPLOY_DIR`; replaced as a whole, so its rig files always match the program),
the menu entry and a launcher on the desktop pointing at it. It refuses a `DEPLOY_DIR` that
is not an earlier deploy, and names older `~/wfba2-<version>-linux-<arch>` unpacks without
removing them. Copying only a new `build/release/wfba2` over an older unpack leaves its rig
files old (2026-12-19: the IC-7110's attenuator steps were missing and ATT on SUB stuck).

```bash
make deploy
```

`make install` puts the program in `/usr/local/bin`, the rig files in
`/usr/local/share/wfba2/rigs` (where the program looks, next to its `bin`), the menu entry
and the icon in `/usr/local/share/applications` and `/usr/local/share/icons/hicolor`, and the
docs in `/usr/local/share/doc/wfba2`. It does not elevate: run it as root yourself, or pick
a prefix you can write. `make uninstall` with the same `PREFIX` removes it all; `DESTDIR`
stages it for packaging.

```bash
make install
```

```bash
make install PREFIX="${HOME}/.local"
```

Without installing, a menu entry with the icon, for your own user (no root): `tools/install-desktop.sh` in the
source tree (it points at `build/release/wfba2`, or give the program's path), or
`bin/install-desktop.sh` in the unpacked archive. It writes
`~/.local/share/applications/wfba2.desktop` and the icon in `~/.local/share/icons/hicolor`;
`--desktop` also puts a launcher on the desktop (`xdg-user-dir DESKTOP`, else `~/Desktop`);
`--uninstall` removes them all. Run it again after moving the program.

```bash
tools/install-desktop.sh
```

A `git pull` does not move the libx6100_app submodule; `make` stops when it is not at
the commit wfba2 records. Update it with:

```
git submodule update --init --recursive
```

or pull both at once with `git pull --recurse-submodules`.

## Running

```
build/release/wfba2
build/release/wfba2 --connect
build/release/wfba2 --connect 'IC-7610 shack'
build/release/wfba2 --connect --scope both
build/release/wfba2 --connect --trace 2> civ.log
```

`--trace` writes every CI-V frame sent (`civ >`) and received (`civ <`) in hex to stderr,
and each window's size and where the mouse wheel and the dials act (`trace:` lines),
to see what a rig answers.

- **Connect Set** (toolbar): saved connections, up to 16, as the libx6100_app connect
  page. Picking one fills the form and makes it the one Connect uses; Save keeps the form
  under its name; Delete removes
  the picked one; Connect connects with the form. While not connected the status bar shows
  which one Connect uses: `Disconnected  <name>`.
  **Internal address** (optional, per connection; 2026-12-25): a second address, `host` or
  `host:port` (the control port when none is given), tried when the server does not resolve
  or gives no answer for 3 s, in turn until one answers (libx6100_app addition 93). For a
  router without hairpin NAT: the public address from outside, the rig's own at home. The
  status bar then says `(internal address)`. The CI-V and audio ports are the ones the rig
  announces, at both addresses.
  **RX gain** (100-1600 %, per connection; 2026-12-12): the received audio after AF, with a
  soft limiter over 0.7 of full scale, for rigs whose LAN audio is low (an IC-9700 peaked
  about 30 dB under full scale at AF 100 %; its own SET > Connectors > AF/IF (USB/LAN)
  Output > AF Output Level gives 6 dB more at 100 %).
  The main window has it live as **RX GAIN** in dB (0 to +24, +18 dB = 800 %): beside
  RF POWER and CW PITCH on every rig. A change is kept in the
  connection in use (and its saved entry) once the slider has stood still for 1 s. With the
  rig at 50 % LAN output, +18 dB brought mastered music to about the same peaks as a local
  source.
  CW PITCH shows its frequency beside it (`600 Hz`, the slider's value while it is dragged;
  labelled PITCH in that row).
- **Remote** (toolbar): the rig on / standby, as RS-BA1's (standby - on - standby: the rig
  keeps its LAN in standby, its Power OFF setting for remote on Standby). Blue while the rig
  is on; a click
  asks "Stby?" and a second click within 3 s sends it to standby and then disconnects (the
  LAN connection goes too, 2026-12-12; as a profile switch or Exit does); connected again, a
  click switches it on ("switching
  on ..." until it answers). Dim on a rig without Power Control
  in its rig file (the X6100: it is the computer that runs the server, nothing could switch
  it on again).
- **Connect** (toolbar): connects with the values last used, or disconnects. RX audio
  plays on the output device picked in **Option > Audio** (the default output unless
  one is picked).
- **Mouse wheel on sliders and lists**: over any slider (RF GAIN, AF, SQL, RF POWER,
  the PBT and notch sliders, MIC SET, ...) a notch steps it by about 1 % of its range,
  as a drag would; over the Memory table it scrolls three rows a notch.
- **F-INP**: a frequency typed in for the selected receiver, on a pad laid out as the rig's
  (1 2 3 / 4 5 6 / 7 8 9 / . 0 ENT) or on the keyboard (Enter). MHz: `145` ENT is
  145.000 MHz, `14.074` ENT 14.074 MHz; backspace and close in the pad's title row. The
  key sits under XFC (two receivers) or in SIGNALING (one receiver).
- **Tuning**: the big dial tunes MAIN, the small dial lower right tunes SUB (drag them
  round with the mouse); the mouse wheel over a dial, or over the MAIN or SUB half of
  the display, tunes that receiver. A click on a frequency digit's upper half adds one
  there, on its lower half takes one off (as in libx6100_app). **TS** steps through the
  tuning steps of its own receiver (the one by the big dial MAIN's, the one by the small
  dial SUB's; each receiver keeps its own; the app's steps, 1 Hz to 100 kHz with 6.25 and
  8.333 kHz, the latter on the airband grid, 2026-12-19), **1Hz** tunes MAIN in 1 Hz steps and shows
  the 1 Hz digit.
- **Receiver controls**: the LCD shows each receiver's own BW, SFT, ANT, P.AMP, ATT,
  NOTCH, AGC, NB and NR, and its S meter. The left column (ANT, P.AMP, ATT, IP+, AGC,
  NB, NR) acts on the selected receiver; TUNER, MONI, BK-IN, COMP and TBW on the rig.
  BK-IN steps OFF, BK-IN, F-BKIN, or OFF and BK-IN where the rig file goes no further
  (IC-7300, 905 and older rigs).
  ANT steps through every antenna the rig has (ANT1-4 on the IC-785x and 7760, ANT1 / 2
  on the 7610); a long press switches RX-ANT (the RX ANT IN / OUT jacks) for the antenna
  in use, as the rig's own key. With RX-ANT on the LCD shows `ANT2 RX`, and the ANT LED
  is RX-ANT on those rigs (core addition 72).
  On the IC-785x the long press steps ANT-RX I/O instead (OFF, A, B: 16 53, as its CI-V
  reference has it; the rig refuses RX-ANT with I/O A set), shown as `ANT1 IO-A`; a change
  made on the rig shows within about 4 s.
  The LCD's bottom row shows the rig's supply right of BKIN: `13.8V  1.2A`, Vd and Id
  (libx6100_app addition 74: read about every 0.6 s, Id faster while transmitting; volts
  only on the X6100). Icom has no CI-V command for temperature.
  ATT is greyed out where the rig has none (the IC-705 above 4 m: the rig file's
  AttenuatorMaxHz). In WFM the BW tag shows 200k and the filter WIDE, and FILTER does
  nothing (one fixed filter there).
  The FILTER panel (FILTER, TWIN-PBT, PBT-CLR, NOTCH, APF, TPF, DIGI-SEL) and the gain
  panels (RF GAIN, SQL, AF, MUTE) have a MAIN and a SUB side. **MAIN** / **SUB** select
  the receiver, **M=S** and **CHANGE** copy and swap (CHANGE: SQL, RF GAIN, AF and MUTE
  swap with frequency, mode and filter, 2026-12-22; SQL and RF GAIN as last known per
  receiver: on the IC-7110 / 9700 once that receiver was selected or its slider moved),
  **RIT** / **dTX** / **CLEAR** and
  the RIT dial (10 Hz a step, only while RIT or dTX is on, as the rig's knob) set the RIT;
  the offset shows above RIT / dTX on the LCD (+0.03). The MODE keys switch the selected receiver
  (SSB toggles LSB / USB, CW, RTTY and PSK their reverse), the BAND keys recall the rig's
  band stacking register of that band, frequency and mode as its own band key does (a band
  without one: the last frequency and mode there in this session, the FT8 frequency the
  first time). A LED is lit, a tag bright, while the rig reports the function on; values
  changed on the rig itself show within a few seconds. **AF** and **MUTE** set wfba2's own
  level per receiver (MAIN the left channel, SUB the right; that takes a 2ch RX codec in
  Connect Set, on a 1ch codec the rig mixes both and MAIN's act on all), not the rig's AF gain, and are kept between runs. **APF**
  works in CW only and **TPF** in RTTY only (as on the rig); they are dim otherwise.
  **AIR** (IC-705, IC-7110: rigs whose file has the airband) goes to 124.000 MHz in AM the
  first time (2026-12-19). **GENE** goes to general coverage (9.600 MHz the first time). **TONE** (FM only) steps
  the selected receiver through OFF, TONE and TSQL (on rigs with Tone Squelch Type, the
  IC-705 and IC-9700: OFF, TONE, TSQL, DTCS; the DTCS code in Set Mode). **SET** in the left column opens Set
  Mode.
- **TX**: **TRANSMIT** keys and unkeys (red while keyed); TX audio comes from the input
  device picked in **Option > Audio** (the louder of its two channels, 2027-01-02). **TUNE** starts the tuner. **MIC SET** opens a panel with the
  rig's mic gain, the LAN TX level (100-400 %, as in Connect Set) and a 1 kHz **TEST
  TONE** in place of the microphone. In TX the S/Po row shows Po, and ALC, COMP and
  SWR light up. The end of the Po scale shows the band's full power (200W, 100W, on the
  IC-9700 10W on 23 cm; a 10 W portable such as the IC-705 5W on its battery or charger,
  Vd under 10 V), and beside **RF POWER** its setting in % and the watts that
  gives on MAIN's band (a quarter in AM). Safeguards from libx6100_app: no PTT without
  a microphone or while another client holds TX, none on WFM or the airband (108-137 MHz,
  the rig cannot transmit there; the status bar says "No TX on ...", 2026-12-22; out of
  band elsewhere still goes to the rig), the PTT time-out from Connect Set (the
  status bar counts down), PTT drops within a second if wfba2 stops (heartbeat), and
  after three SWR readings of 3:1 or more.
- **SPLIT / DUP**: a click on SPLIT switches split off when it is on; on a rig with a
  duplex offset (IC-9700, IC-705) it steps DUP- / DUP+ / off in the two-receiver layout,
  elsewhere it switches split on; DUP (one-receiver layout) steps DUP- / DUP+ / off. A
  long press on SPLIT opens a box to type the split TX frequency in MHz (the receiver not
  selected, or VFO B; split is switched on with it), or the duplex offset while DUP- /
  DUP+ is on; a long press on DUP types the offset (0.6, 1.6, 7.6, ...). Tone: **TONE**
  steps OFF / TONE / TSQL, the tones themselves are in **Set Mode**.
- **BAND keys**: a click goes to the band, where this receiver was on it in this session
  (else the rig's latest band stacking register, else the band's default). A long press
  lists the band's three stacking registers as the rig's BAND STACKING REGISTER screen
  (`1  144.300.000  USB`); a click on one goes there: its frequency and mode, then its tone
  mode, tone and TSQL, and on the IC-9700 / 705 / 905 its duplex and offset (libx6100_app
  addition 61; wfview takes frequency and mode only). A plain BAND key leaves those to the
  rig, which keeps them per band. The rig's registers are read, not written.
- **Scope(MAIN)** / **Scope(SUB)** (toolbar, or `--scope main|sub|both`): the spectrum
  scope of that receiver in a window of its own, as RS-BA1's: spectrum above,
  waterfall below. With one window open the radio shows that receiver's scope, with
  both open it sends both (dual scope). Header: ATT, M / S / T, HOLD, the speed
  arrows and the scope mode (click each to step it), MAIN / SUB and the grid. The
  edges show the span in CENTER (-25k / +25k) and the edge frequencies in FIX /
  SCROLL; in CENTER and SCROLL-C a click on an edge or the wheel over them narrows or
  widens the span, in FIX and SCROLL-F a click steps the fixed edge down / up. A click on
  the grid steps the span (round) or the fixed edge (1-4, round), as RS-BA1. On a rig
  with one scope (IC-9700, IC-7110) there is one scope window, no Scope(SUB) tile or menu
  item (2026-12-18; greyed out before), and the
  window shows MAIN or SUB as the rig's scope does. The receiver's passband shows in
  green behind the waveform, as in libx6100_app: the filter width on the filter's side of
  the carrier (USB / LSB) or centered (CW, RTTY, AM, FM), WFM 200 kHz.
  Bottom: ON, REF level (wheel, or click its left / right half: 0.5 dB), VBW and
  Averaging (click: the rig's own, one for both windows; on a rig without it, the X6100,
  wfba2's, kept per window between runs), MAX HOLD CLEAR and **SET**. A click
  in the spectrum or waterfall tunes the receiver there (on its tuning step), the wheel
  over it tunes it by steps.
  Closing a scope window closes only that window.
- **No scope window, no scope data** (2026-12-25, libx6100_app addition 94): the rig sends its
  scope data only while Scope(MAIN) or Scope(SUB) is open (27 11, an IC-7110: about 43 kbit/s);
  before, it came all the time. The rig's own scope stays on; ON in the window switches that.
- **SET** in a scope window (RS-BA1's Spectrum Scope Setting): General has scope
  during TX and the CENTER type display (the rig's), max hold (OFF / 10 s / ON),
  marker position, waveform type and colours (click a colour to step it; Default
  Colors), waterfall speed, peak colour level and marker auto-hide, kept in
  `wfba2.conf` for both windows. Fixed Edges lists the rig's four edges for each band
  range; pick a row, type low and high in MHz, SET.
- **CW** (toolbar): a drop-down with the memories M1-M8 (a click has the rig key it),
  **CW Keyer...** and **CW Decoder**. The CW Keyer panel: memories M1-M8, edited in place
  and kept between runs; **SEND** (or Enter in the field) has the rig key it, **STOP**
  stops it; the rig's key speed. The **CW Decoder** window (also under View) decodes
  MAIN or SUB in CW / CW-R at the rig's CW pitch: the text, the speed in WPM, the tone
  level and **CLEAR**; it hears the audio before AF and MUTE (SUB needs a 2ch RX codec).
  The decoder is x6100_trx's (libx6100_app addition 36); it can put a stray character
  before the first letter after silence. **Voice** (toolbar): plays the rig's voice TX
  memories T1-T8, **STOP** stops.
- **D-STAR** (toolbar D-STAR, also View > D-STAR; IC-9700, IC-705, IC-7110, IC-905; the tile only on rigs
  with D-STAR, lit while the window is open; left open, it stays closed while the rig in use
  has no D-STAR, an IC-7851 say, and comes back where it was with the next one that has):
  what the rig transmits with, as its
  DV screen shows it: MY and its note, UR, R1 and R2 in fixed cells, the route they make
  (Local CQ, Gateway CQ, Reflector REF030 C, Repeater PI1ALK B, Echo, ...) and the TX
  message (libx6100_app additions 63, 64). Keys set a route from the local repeater the rig
  has in R1 (pick it on the rig, DR): **LOCAL CQ** (UR CQCQCQ, R2 blank), **GW CQ** (R2 the
  repeater's gateway, `PI1UTR G`), **ECHO**, **INFO**, **UNLINK**, and with a target typed
  or picked from "used before": **LINK** a reflector (`REF030 C` sets UR `REF030CL`),
  **ROUTE** to another repeater (`PI1ALK B` sets UR `/PI1ALKB`), **CALL** a station. The
  key of the route in use is lit. Repeaters, reflectors and calls used, from the rig's
  own DR mode or from here, are learned (wfba2.conf: `dstar_rpt`, `dstar_ref`,
  `dstar_call`, 12 each, newest first). Only UR / R1 / R2 are set; MY and the message stay
  the rig's. **RECEIVED** (libx6100_app addition 69): the station heard in DV, read from the
  rig while MAIN is in DV (it sends none of it over the LAN on its own): FROM and the UR it
  called in cells, its note, R1 / R2 and its message, nothing scrolling; a green frame and
  "receiving" (with BK, EMR or packet loss) while the rig receives a call, then "heard 0m12s ago".
  A caller heard only before the connect (the rig keeps its last one) is not shown, nor
  its message and position: "nothing heard yet" until one is heard while connected
  (2026-12-14, as the app and x6100_trx).
  **REPLY** (top right of RECEIVED, 2026-12-14) sets UR to that caller through the gateway
  (Call PA3XYZ), as the app's route list and x6100_trx's route panel; only for a caller
  heard while connected, and the call goes into the CALL list.
  **HISTORY** (under RECEIVED, 2026-12-23): every caller heard this session, newest first
  (at most 100): UTC, caller and note, UR, R1 and its message; the same station again
  counts too (the receive status busy again without a new caller). It fills while the
  window is closed. A row puts its caller into CALL, to call it back with the CALL key;
  **CLEAR** empties it. The window is 222 pixels taller for it (a size kept from before
  scales it: drag it taller once).
  Decoded as Icom's CI-V reference has it and the IC-9700 answers (traces 2026-12-11;
  `--trace` logs it raw: `rig: DV RX call ... raw ...`). Under it the GPS / D-PRS position the
  caller sends (libx6100_app addition 70): locator, latitude / longitude as the rig shows
  them, altitude, course and speed, the time it was sent (UTC), and its GPS message. With it the
  distance and bearing (`34.8 km 154 deg`, libx6100_app addition 71) from the rig's own
  position (GPS Position, 23 00: its GPS or manual position), or, when the rig gives none,
  from `my_locator=JO22KI` in wfba2.conf (4, 6 or 8 characters).
  **R1 RPT / USE** (2026-12-16, libx6100_app addition 79, as the app and x6100_trx): the
  rig's own repeater list cannot be read or chosen over CI-V, and R1 alone leaves the rig on
  its old frequency, so each repeater the rig sits on (MAIN in DV, R1 a repeater with its
  module, DUP- / DUP+ with the offset; from DR or set by hand) is learned with its frequency
  and shift (wfba2.conf `dstar_acc`, 12, newest first; simplex is not learned). Pick one
  (`PI1ALK C  145.7375 -0.6`) and USE: VFO Mode (07, DR left), after 400 ms MAIN's
  frequency, DV, duplex and offset, then R1 / R2 with the route in use kept (Local CQ when
  none); nothing is learned for 6 s meanwhile. USE needs no repeater in R1. Only with MAIN
  selected: with SUB selected the duplex read and 07 are SUB's, so nothing is learned and
  USE says "Select MAIN first". Tested on the fakerig, not yet on the radio.
  Call signs, routes and messages in the D-STAR window and on the caller card are in DejaVu
  Sans Mono (2026-12-17; Montserrat's I is a bare bar next to its 1, PI1UTR): a serifed
  I, a 1 with a base, a dotted 0 (src/ui/ui_font_mono_*.c, Bitstream Vera licence).
  **Caller card** (2026-12-16, libx6100_app addition 78, as the IC-9700's own RX pop-up,
  the app and x6100_trx): a caller heard while connected, with MAIN or SUB in DV, opens a
  card over the LCD, on the other receiver's half (the DV frequency stays in view), with or
  without the D-STAR window: the call and its note large, green with `RX` while it is
  received, then `heard`; its message; its position, distance, bearing and locator (only
  when the GPS data is the caller's own, PA3XYZ or PA3XYZ-7; the distance from my_locator
  when the rig gives no position); the route the rig transmits with (amber for Echo / Info
  / Unlink) and `R1 ... to ...`. It goes 10 seconds after the caller ends, or at a click,
  till the next caller. The rules are the core's (core/dv_card.c).
- **FreeDV (RADE)** (toolbar FreeDV, also View > FreeDV (RADE), 2026-12-24; the tile's caption
  cyan while it receives, red while it transmits): receives FreeDV's RADE digital voice
  (V1 or V2) on MAIN or SUB. RECEIVE starts it: the receiver's audio goes through the RADE
  decoder (rade_c, FreeDV's C library) and the decoded speech is played in place of the
  modem tones, at that receiver's AF and MUTE; silence while there is no sync. The window
  shows SYNC (green), the SNR, the frequency offset, TUNE HIGHER / LOWER when the signal is
  outside the receiver's range (V2) and the ends of over. Tune the rig in USB to the
  station's frequency with a filter of about 3 kHz. Closing the window leaves it receiving;
  RECEIVE again, or quitting, stops it. The caller's call sign shows as DE PA3XYZ (FreeDV's
  reliable text: in V2 streamed through the over, decoded after one cycle of the text, some
  4.5 s for a call sign of up to 8 characters, and again each cycle; in V1 sent once in the
  end-of-over frame), and in the log; it stays until the next one.
  Transmit (2026-12-24): with **TX RADE** lit (kept only with REMEMBER FOR THIS RIG, so TRANSMIT does not
  send RADE by surprise) and RECEIVE on, TRANSMIT keys the rig and sends RADE (the V1 / V2
  chosen) made from the microphone, with **MY CALL** (kept) in the reliable text: streamed
  in V2, in the end-of-over in V1. TRANSMIT again sends the end-of-over frame, then PTT
  drops, the audio latency and 200 ms after that frame (the rig plays it that much later). The modem audio takes the microphone's place (libx6100_app
  addition 89), so the LAN TX level of MIC SET sets its level and the PTT time-out and the
  no-TX-on-WFM / airband check stay; the modem starts a quarter second after keying (a
  cushion, so it never runs dry). Set the rig to USB (or USB-D) with no compression and the
  ALC barely moving. Receiving pauses while transmitting (rade_c has one RADE for both).
  The line at the bottom shows the receiver's mode (2026-12-25), or in amber why it is wrong:
  FreeDV has standardized on USB for RADE, so V2 off USB is warned of; V1 on LSB is not
  (older V1 stations used LSB on 40, 80 and 160 m); any other mode is.
  While searching (2026-12-25) the row under the buttons shows it at work: MATCH, V2's detector
  over the last second as a share of what sync takes (noise gives about 35-60 %), and AUDIO,
  the level; TUNE HIGHER / LOWER, no audio from the rig or silence (squelch?) in amber. V1 has
  no MATCH: rade_c does not give its detector. Each value keeps its own columns.
  `FDV_DUMP_TX=file` writes the speech the encoder got (raw, 16-bit, 16 kHz).
  **USB-D 1.2k (V2)** (2026-12-26, off by default; kept with REMEMBER FOR THIS RIG): V2 is only
  about 830 Hz wide, so with this ticked RECEIVE sets the receiver to USB-D with FIL2, and the
  roofing filter to 1.2 kHz on an IC-7850 / 7851, and RECEIVE off, V1, the other receiver or
  Disconnect puts mode, filter and roofing back. Set FIL2 of USB-D to 1.2 kHz on the rig once:
  its width is only read, and the bottom line says in amber when it does not fit. Another band is
  set so too (not where it is on FM, AM or DV) and each band gets its own mode back: the one in
  use at RECEIVE off, the others when they are next selected. A mode chosen
  by hand meanwhile stays. RECEIVE that comes on by itself at a connect leaves the rig as it is:
  press it off and on (libx6100_app addition 95).
  **REMEMBER FOR THIS RIG** (2026-12-25; per saved connection since 2026-12-26): ticked, the
  next connect with it starts as it was left: V1 / V2, MAIN / SUB, RECEIVE (the receiver's own
  audio is then muted from the start) and TX RADE. Not ticked: MAIN, V2, both off. A connect
  to another rig always takes that rig's, so TX RADE lit for one does not stay lit for the
  next; the same rig connected again leaves RADE as it is. REPORTER, MY CALL and GRID are the
  station's: kept, one for all.
  FreeDV Reporter (2026-12-24): with **REPORTER** lit (kept), MY CALL and **GRID** (the
  locator, 4 to 8 characters; the same `my_locator` the D-STAR distances use) set, the station
  is listed on [qso.freedv.org](https://qso.freedv.org/) while RECEIVE runs and a rig is
  connected (2026-12-26: not before a connect, nor after a disconnect): the receiver's
  frequency and USB / LSB, RADEV1 / RADEV2 and whether it transmits, and each call sign
  decoded with its SNR. The protocol is freedv-backend's (socket.io over a plain websocket
  to port 80, role `report_wo` as ezDV: wfba2 sends, it shows no list of other stations); a
  thread of its own does the network. The line under GRID says what it does: cyan while
  listed, amber while it connects or failed (again in 30 s, 2 minutes after a refusal, with
  the server's reason). `fdvr_host=host[:port]` in wfba2.conf points it at another server.
  Built without RADE (`make RADE=0`) the window says so.
- **C4FM** (toolbar C4FM, also View > C4FM, 2027-01-02; the tile's caption cyan while it
  receives, green while there is a signal): receives Yaesu System Fusion on MAIN or SUB,
  through the rig's own FM receiver. Set the rig to **FM, FIL1** (the widest) and press RECEIVE.
  While a C4FM signal is there its speech is played in place of the receiver's audio, at that
  receiver's AF and MUTE; between signals the receiver is heard as always, so analog FM on the
  same channel still works. The window shows SYNC (green), the mode (DN: V/D mode 2, V/D1:
  V/D mode 1, VW: voice full rate, DATA), BER (bits wrong), the audio level, the DG-ID with NET
  for a signal that came over the internet, and the overs; DE, VIA (the repeater) and TO
  (ALL for everyone), dimmed when the over has ended and kept until the next. **HEARD** lists
  each over with a call sign, newest first: UTC, call sign, mode, repeater, seconds; CLEAR
  empties it, and it is not kept between runs. Closing the window leaves it receiving; RECEIVE
  again, or quitting, stops it. **REMEMBER FOR THIS RIG**: as FreeDV's, per saved connection.
  The audio needs no setting: the de-emphasis and the speech filter of the rig are undone by
  the decoder, and 48 or 16 kHz audio both do. A rig set to send its 12 kHz IF over the LAN
  (LAN AF/IF Output: IF) works too, with the audio at 48 kHz; the IF itself is muted, so analog
  FM is not heard then. Receive only. Tried with a recording of a real repeater through
  fakerig, not yet on the air; V/D mode 1 and voice full rate with made signals only.
  Built without mbelib (`make MBE=0`) the window says so and there is no speech.
- **C4FM TEST TX** (the C4FM window's bottom row, 2027-01-02): does the rig send C4FM cleanly?
  **It transmits**: low power, a dummy load. It sets MAIN to FM-D, FIL1, keys the rig and sends
  about 10 s of a fixed DN signal (MY CALL of the FreeDV window, silence for voice) in place of
  the microphone, then unkeys and puts the mode back, also after TEST TX or TRANSMIT pressed
  again or a disconnect. Not from DV. Speech is not sent: this is the test before that.
  - **Hear it on another rig** set to its 12 kHz IF over the LAN (LAN AF/IF Output: IF), 48 kHz
    audio, FM, FIL1, in a second wfba2 with RECEIVE on: the status line then shows the deviation
    (should be 2.70 kHz: set LEVEL), the symbol error (under 30 % is good) and "inverted"
    where the signal came in upside down. Both rigs turn up in that: compare with a Yaesu
    radio heard the same way, and tick INVERT when the two differ. A Yaesu radio or a hotspot
    that shows the call sign is the best proof.
  - **BER alone says little**: the receiver here undoes a rig's filters and takes a signal
    upside down, other radios do neither.
  - **Nothing decoded from the IF, but it is from the FM audio**: the rig raises the highs
    (pre-emphasis). Turn on its 9600 bps setting if it has one, with FM-D unticked if that
    wants plain FM, or tick DE-EMPHASIS (it needs more LEVEL).
  - LEVEL (-30 to -6 dB) is that of the outer symbols; MIC gain and the LAN TX level do not
    change it, the rig's own LAN MOD Level does. TX codec: LPCM 16 bit, 48 kHz. Tone (CTCSS) off.
- **Scope(Audio)** (toolbar, also View > Audio Scope): the spectrum and waterfall of the
  received audio of MAIN or SUB, computed by wfba2: the rigs send no audio scope data
  (the audio scope on the 7610 / 785x display stays in the rig). It hears the audio before
  AF and MUTE, as the CW decoder (SUB needs a 2ch RX codec). **TX** shows the TX audio
  instead (libx6100_app addition 66): while keyed as it goes to the rig (MIC gain, TEST TONE),
  while not the microphone with its gain, a check without transmitting; keyed from wfba2
  the scope shows TX by itself and goes back at the unkey. Header: MAIN / SUB / TX, **SPAN**
  (1k-24k: 18k / 24k for WFM at 48 kHz; at most half the sample rate, shown whole once
  before going round; the rig's own LAN audio may end lower, WFM near 5.3 kHz on the
  rig tested), **AVG** (OFF / 2 / 4 / 8), **REF** (the top,
  0 to -60 dBFS) and **RANGE** (60-120 dB), a click steps each round; kept between runs.
  The strongest tone in the span shows top right (PEAK, Hz and dB): a CW signal's pitch.
  On a two-receiver rig with Dual Watch on, MAIN and SUB show side by side, each with its
  own spectrum, waterfall and peak. The look is the RF scope windows' SET: waveform type,
  fill, line and max hold colours, max hold (OFF / 10 s / ON) and the waterfall's peak.
- **Set Mode** (toolbar): the rig's level settings, NR, NB and APF level, DIGI-SEL
  shift and filter shape for the selected receiver, COMP level, MONI gain, VOX and
  anti-VOX gain for the rig, and the tone and TSQL frequencies (the CTCSS tones).
- **Memory** (toolbar): a window of its own (2026-12-22), so it can sit anywhere on the
  screen, beside the main window; its place and size come back at the next start, as the
  other windows'. The rig's memory channels in a table (read when it opens, or **READ
  ALL**); pick a row (shown grey) for **RECALL** (to the VFO), **WRITE** (what the selected receiver is
  on into it, also in DR: frequency, mode, duplex and offset, tones, UR / R1 / R2, as a
  record over a channel already read; MW when none is) or **CLEAR**. The edit row
  rearranges the list, each step written to the rig at once (2026-12-22; was kept until a
  WRITE BACK, and meanwhile the other keys stood grey): **▲** / **▼** move the picked
  channel, **INSERT** puts an empty channel in before it (the last channel must be empty),
  **DELETE** takes it out (the rest move up). The channels that changed are written with
  every field as read (tone, duplex, DV call signs, name), the ones now empty cleared, and
  all read again; the keys are grey only while that is written, and the title (and the log)
  says what each step did, or why nothing changed. Editing needs every channel
  read first. Under the table the picked channel's **NAME**, **FREQ** (MHz: 145.5, 145.500
  or 145.500.000), **MODE** (the rig file's modes), **TONE** (KEEP, OFF, TONE, TSQL) and its
  CTCSS tone; **SET**, or Enter in NAME or FREQ, writes them together (2026-12-22), the rest
  of the channel as the rig holds it (duplex and offset, DTCS, D-STAR calls, the split TX
  set). A channel is so made or changed without tuning the rig first: an empty channel gets
  a FREQ and is made new (filter 1, no data mode, blank calls). KEEP leaves a DTCS or other
  tone setting as it is; another mode drops the data mode. Names: 16 characters on the
  IC-705 / 7110 / 9700, 10 on the IC-7610 / 785x, printable ASCII. The fields follow the
  channel as read back, except what was just typed. Channel 0 (IC-705, IC-7110) works as any
  other. In the MEMORY
  panel of the main window **MEMO**
  down / up step through the channels, **MW** writes and **M-CLR** clears the one shown.
  **MP-W** / **MP-R** are memo pads kept by wfba2 (the rigs have no CI-V command for
  theirs), as the rig's: MP-W writes the selected receiver's frequency and mode to the
  newest of 5 pads (the oldest drops off), MP-R recalls them newest first, one older each
  press, and round again. They are kept between runs.
- **Exit**, closing the main window or Ctrl-C disconnect cleanly first. The window
  positions and sizes, and the scope windows that were open, come back at the next start;
  a scope, audio scope or CW decoder window closed and opened again comes back where it
  was. They stay
  above the main window (a click on it does not hide them) but not above other programs.
  wfba2 uses X11 whenever there is one, on a Wayland desktop its XWayland, even when the
  desktop sets `SDL_VIDEODRIVER=wayland`: only X11 lets a program place its windows. The
  log says which (`video driver x11 ...`); without X11 it says so and SDL picks (under
  Wayland the saved places are then not used). Another driver set by hand (dummy,
  offscreen, kmsdrm) is kept.
- **One-receiver rigs** (IC-705, X6100): the window changes to RS-BA1's one-receiver layout
  when such a rig connects: one LCD with DUP and SPLIT, one FILTER column, SPLIT / DUP /
  A/B / A=B in the VFO panel, a SIGNALING panel (TONE), only the MAIN gain column (the
  RF POWER / PITCH / RX GAIN row and the MAIN column stay where every rig has them, so the
  sliders do not move on connect; 2026-12-13), one dial and a
  single Scope(MAIN) next to Scope(Audio). The BAND keys follow the rig file for every
  rig (60 m on every HF rig, 2 m, 70 cm, 23 cm, 4 m where the rig has them), and a DV key appears for rigs with
  DV.
- **Clock** (status bar, right): the computer's time in ISO 8601, UTC and local time with
  its offset: `UTC 2026-11-29T15:11:45Z LT 2026-11-29T16:11:45+01:00`.
  Left of it, while connected, the network as wfview shows it: `latency  152 ms | rtt
    3 ms | loss     0 /    1234`, each in a field of its own width so nothing moves
  (the RX audio buffered, the ping round trip, the packets the
  radio asked for again out of those sent).
- **Window size**: every window can be resized and fills it. The main window scales,
  its menu, toolbar and status bar run across the full width and the panels sit in the
  middle. The scope window lays itself out again: the plot as wide as the window,
  spectrum and waterfall sharing the height as at the design size.
  A window with more pixels than its design size has points - on a Retina Mac, a scaled
  Wayland desktop, or simply made larger - is drawn for every pixel (2027-01-01,
  `src/ui/ui_hidpi.c`): text from outline fonts at the size needed, lines, meters and the
  scopes' curves at the screen's own resolution, sharp at any size. The waterfall keeps the
  rig's points. At one pixel to a point nothing changed. A window smaller than its design
  size is still scaled down and smoothed. `--trace` logs which: `drawn in pixels`,
  `whole pixels` or `smoothed`. The outline fonts (`src/ui/ui_font_ttf.c`, written by
  `tools/ui-font-ttf.sh`) are Montserrat, Font Awesome 5 Free (SIL Open Font License) and
  DejaVu Sans Mono, cut down to the characters used.
- **Menus**: File (Connect / Disconnect, Connect Set, Exit), View (the scope windows
  and panels, ticked while open), Option (**Audio**: the RX output and the microphone
  from the SDL devices there are, applied at the next connect, a device that is gone
  falls back to the default; MIC SET; **Arc meter**: the multi-scale arc meter of
  libx6100_app per receiver in place of the bars (the GROUP row gives way to them), kept
  between runs; **SUB band read (IC-9700, IC-7110)**, on by default: SUB is read once at connect by
  selecting it a moment, then every second from its band's stacking register, which does
  not change the rig's display (see Rigs; off: SUB is not read), Help (About: the
  wfba2 and libx6100_app commits).
- **Window icon**: an S meter over a strip of waterfall (libx6100_app's app icon), drawn in
  code, for the main, scope, audio scope and CW decoder windows.

Settings: `~/.config/wfba2/connections.conf` (mode 0600, it holds passwords) and
`wfba2.conf` (keyer memories, window positions, scope look, audio devices, AF / MUTE,
meter type, the CW decoder and audio scope windows) there, or
`$WFBA2_CONFIG_DIR`. Rig files: `$WFBA2_RIG_DIR`, else `../share/wfba2/rigs` next to the
program, else the submodule's `rigs/` in the source tree.

`make shot` renders the main window to `build/release/shot.png` without a display.

`make static` links SDL2 into the program (`build/release/wfba2-static`, 2026-12-23); glibc and
the desktop libraries SDL uses (X11 / Wayland, ALSA / PulseAudio) stay shared: most
distributions have no static library for them, and they belong to the machine anyway. It
also writes stripped copies and lists the sizes; on Debian: 1.6 MB stripped as usual, 3.5 MB
with SDL2 inside (7.2 / 9.4 MB with debug information). A fully static binary would need
SDL2 and alsa-lib built from source.

`make static SDL2_SRC=build` builds SDL2 2.32.10 from source first (`tools/sdl2-static.sh`, once,
into `build/sdl2-static`; `make clean` leaves it): the release tarball from GitHub, checked
against its SHA-256, configured static only. That SDL loads X11 / Wayland and ALSA /
PulseAudio itself when it starts, and the C++ runtime of the FreeDV text decoder is linked in too
(2026-12-31), so the program links against glibc alone (`ldd`: libc,
libm) and runs on whatever desktop the machine has; 4.0 MB stripped. For distributions without
a static `libSDL2.a`, such as openSUSE Tumbleweed (sdl2-compat, shared only). It needs
cmake, curl and the -devel packages of X11 (libX11, libXext, libXcursor, libXi, libXrandr,
libXfixes, libXss), Wayland (wayland, libxkbcommon, libdecor), ALSA and PulseAudio to compile;
a backend whose headers are missing is left out of that SDL.
Changing SDL2_SRC relinks the static program. `make dist-static` and `make deploy-static`
are `make dist` / `make deploy` with it: `wfba2-<version>-linux-<arch>-static.tar.gz`, SDL2's
licence in `share/doc/wfba2/licences/`; SDL2_SRC=build works for them too, e.g.
`make deploy-static SDL2_SRC=build`. `make install-static` is `make install` with it (SDL2's licence
with the others; `make uninstall` as ever). SDL2_SRC need not be given: `system` where the
compiler finds a `libSDL2.a`, else `build` (on Tumbleweed plain `make dist-static` builds SDL2).
`make install` and the archives install the program stripped.
The static build works on macOS too, Intel and Apple Silicon (SDL2_SRC=build: no static
SDL2 found there; fixes by Pascal, PA5CAL, 2026-12-24).

**Releases** (2026-12-31): a version is a tag `v0.1`; the archives and Help > About then say 0.1, and
`0.1-3-g<commit>` three commits later. A program needs at least the glibc it was built with
(INSTALL.md in the archive names the version), so the release archive is built on an old
distribution, Ubuntu 20.04 with gcc 10, against the headers of the SDL2 it carries:

```
tools/sdl2-static.sh build/sdl2-static
PKG_CONFIG_PATH="$PWD/build/sdl2-static/install/lib/pkgconfig" make dist-static SDL2_SRC=build
```

It then runs on Debian 11, Ubuntu 20.04, Fedora 30, openSUSE Leap 15.3 and later.

## Testing without a radio: fakerig

`fakerig` (built with wfba2) is a fake Icom LAN radio on this computer. It speaks the
RS-BA1 / wfview UDP protocol and answers every CI-V command of a wfview rig file;
frequency, mode, both receivers, the VFO buttons, meters, transmit and both scopes are
modelled, with a few memory channels and the CW and voice memories it would key or
play, and it sends RX audio (noise, CW "CQ" on MAIN at its CW pitch, a tone on SUB).
As an IC-9700 it answers 25 / 26 for the MAIN band, as the real rig, and keeps to its
firmware's rules (a CI-V study of firmware E1.50): commands with no table entry refused
(above 28, 12, 1D) or ignored (F0 and up, 00 / 01), one FE enough to sync, frames over
0x80 bytes dropped, 07 D1 refused with dual watch off, satellite mode's refusals, band codes
00 / 04 refused, memory groups 01-03 and satellite memories 01-99, 1A 05 0129 read only,
27 13 an empty placeholder. `make test` checks each rule byte for byte.

```
build/release/fakerig --rig IC-785x
build/release/fakerig --rig IC-7760 --user me --pass secret --port 50001
```

Then connect wfba2 to `127.0.0.1`, control port `50001` (any login unless `--user` /
`--pass` are given). On fakerig's console, as if turned on the radio:
`freq main|sub HZ`, `mode main|sub REG`, `select main|sub`, `tx on|off`, `dup +|-|off` (duplex as set on the rig),
`dw on|off`, `gw term|ap|off` (IC-9700: its DV gateway in terminal mode, some commands refused
and no scope, or access point mode, every command refused), `heard CALL [idle]` / `heard off`
(a D-STAR station heard, answered to 20 00-04 in DV, with a position in Utrecht), `gap PERCENT`
(the last PERCENT % of each scope row empty, as a span wider than the data), `status`,
`values`, `quit` (`status` includes the scope state: on, single or dual, REF, HOLD,
mode; `values` lists every value set or stored, per receiver).
The scope honours REF (the trace moves) and HOLD (the trace stands). `--trace` prints
every CI-V command it receives.

`make test` runs wfba2's own tests, including a full session against fakerig.

To try wfba2 against a libx6100_app checkout with changes not yet in the submodule:

```
make APP=../libx6100_app BUILD=build/dev
```

## Licence

GPL-3.0-or-later. See `LICENSE`.
