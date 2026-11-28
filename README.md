# wfba2

A Linux remote control client for Icom LAN radios that looks and works like RS-BA1 v2.
Written in C with LVGL on SDL2. Not affiliated with Icom.

The radio protocol, audio and scope handling come from
[libx6100_app](https://github.com/roelandjansen/libx6100_app), included as a git
submodule. That code builds on wfview's protocol work
([wfview](https://github.com/wf-group/wfview), copyright Elliott H. Liggett (W6EL) and
Phil Taylor (M0VSE), GPLv3).

Status: planning. See `docs/PLAN.md` and `docs/GAPS.md`.

## Getting the source

```
git clone --recurse-submodules https://github.com/roelandjansen/wfba2
```

## Licence

GPL-3.0-or-later. See `LICENSE`.
