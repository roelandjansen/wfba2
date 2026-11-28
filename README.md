# wfba2

A Linux remote control client for Icom LAN radios that looks and works like RS-BA1 v2.
Written in C with LVGL on SDL2. Not affiliated with Icom.

The radio protocol, audio and scope handling come from
[libx6100_app](https://github.com/roelandjansen/libx6100_app), included as a git
submodule. That code builds on wfview's protocol work
([wfview](https://github.com/wf-group/wfview), copyright Elliott H. Liggett (W6EL) and
Phil Taylor (M0VSE), GPLv3).

Status: phase 1 of `docs/PLAN.md`: the main window layout, the Connect Set dialog and
connect / disconnect with the frequency and mode shown. See `docs/GAPS.md` for what
the core still needs.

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

## Running

```
build/release/wfba2
build/release/wfba2 --connect
build/release/wfba2 --connect 'IC-7610 shack'
```

- **Connect Set** (toolbar): saved connections, up to 16, as the libx6100_app connect
  page. Pick one to fill the form; Save keeps the form under its name; Delete removes
  the picked one; Connect connects with the form.
- **Connect** (toolbar): connects with the values last used, or disconnects. RX audio
  plays on the default output device.
- **Tuning**: the big dial tunes MAIN, the small dial lower right tunes SUB (drag them
  round with the mouse); the mouse wheel over a dial, or over the MAIN or SUB half of
  the display, tunes that receiver. **TS** steps through the tuning steps, **1Hz**
  tunes in 1 Hz steps and shows the 1 Hz digit.
- **Exit**, closing the window or Ctrl-C disconnect cleanly first.

Settings: `~/.config/wfba2/connections.conf` (mode 0600, it holds passwords), or
`$WFBA2_CONFIG_DIR`. Rig files: `$WFBA2_RIG_DIR`, else `../share/wfba2/rigs` next to the
program, else the submodule's `rigs/` in the source tree.

`make shot` renders the main window to `build/release/shot.png` without a display.

## Testing without a radio: fakerig

`fakerig` (built with wfba2) is a fake Icom LAN radio on this computer. It speaks the
RS-BA1 / wfview UDP protocol and answers every CI-V command of a wfview rig file;
frequency, mode, both receivers, the VFO buttons, meters, transmit and both scopes are
modelled, and it sends RX audio (noise, CW on MAIN, a tone on SUB).

```
build/release/fakerig --rig IC-785x
build/release/fakerig --rig IC-7760 --user me --pass secret --port 50001
```

Then connect wfba2 to `127.0.0.1`, control port `50001` (any login unless `--user` /
`--pass` are given). On fakerig's console, as if turned on the radio:
`freq main|sub HZ`, `mode main|sub REG`, `select main|sub`, `tx on|off`, `status`,
`quit`. `--trace` prints every CI-V command it receives.

`make test` runs wfba2's own tests, including a full session against fakerig.

To try wfba2 against a libx6100_app checkout with changes not yet in the submodule:

```
make APP=../libx6100_app BUILD=build/dev
```

## Licence

GPL-3.0-or-later. See `LICENSE`.
