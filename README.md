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
- **Connect** (toolbar): connects with the values last used, or disconnects.
- **Exit**, closing the window or Ctrl-C disconnect cleanly first.

Settings: `~/.config/wfba2/connections.conf` (mode 0600, it holds passwords), or
`$WFBA2_CONFIG_DIR`. Rig files: `$WFBA2_RIG_DIR`, else `../share/wfba2/rigs` next to the
program, else the submodule's `rigs/` in the source tree.

`make shot` renders the main window to `build/release/shot.png` without a display.

## Licence

GPL-3.0-or-later. See `LICENSE`.
