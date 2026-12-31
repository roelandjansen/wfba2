# wfba2 0.1

**Quick install guide for Linux (Intel / AMD, 64-bit)**

wfba2 is remote control software for Icom radios with a network connection, in the style of RS-BA1,
with FreeDV RADE built in.
It is free software (GPL-3.0-or-later) and not affiliated with Icom.

## What it needs

| | Minimum |
|---|---|
| Processor | 64-bit Intel or AMD (x86_64). Not for ARM, such as a Raspberry Pi |
| System | Linux with glibc 2.29 or newer: Ubuntu 20.04, Debian 11, Fedora 30, openSUSE Leap 15.3, Tumbleweed, or later |
| Desktop | X11 or Wayland, with ALSA, PulseAudio or PipeWire for the sound |
| Screen | 1100 x 760 for the main window; 1920 x 1080 with the scope windows beside it |
| Disk | 30 MB |
| Network | the same network as the radio, or the radio reachable over the internet |
| Microphone | only to transmit speech |

Nothing else has to be installed: SDL2 and the audio codecs are inside the program.

## Install

Download `wfba2-0.1-linux-x86_64-static.tar.gz` from
<https://github.com/roelandjansen/wfba2/releases>, then in a terminal, in the download folder:

```
tar -xzf wfba2-0.1-linux-x86_64-static.tar.gz
cd wfba2-0.1-linux-x86_64-static
bin/wfba2
```

The program runs from that folder; no administrator rights are needed. To add it to the menu,
and with `--desktop` also to the desktop:

```
bin/install-desktop.sh --desktop
```

To check the download first, with `SHA256SUMS` from the same page: `sha256sum -c --ignore-missing SHA256SUMS`

## Set up the radio

The names differ a little per model. Look in **SET > Network**, or on radios with Wi-Fi in
**SET > WLAN SET > Remote Settings**.

1. Connect the radio to the network: an Ethernet cable, or the radio joined to the Wi-Fi network.
2. Note the radio's **IP address**. A fixed address, or a reservation in the router, saves looking it up again.
3. Set **Network Control** to **ON**.
4. Under **Network User1**, set an **ID** and a **password**. Do not use a password that is in use elsewhere.
5. Leave the ports as they are: **50001** (control), **50002** (serial) and **50003** (audio), all UDP.
6. To switch the radio on from a distance, set **Power OFF Setting (for Remote Control)** to **Standby/Shutdown**.
7. Switch the radio off and on, so the network settings take effect.

The radio accepts one remote program at a time: close RS-BA1, wfview or the other program first.

## Connect

![Connect Set](guide-connect-set.png)

1. Click **Connect Set** in the toolbar.
2. Fill in a **name**, the radio's IP address at **Server**, and the **username** and **password** set on the radio. Control port: 50001.
3. A radio with MAIN and SUB: pick **PCM16 2ch** or **Opus 2ch** as RX codec, to hear them left and right.
4. Click **Save**, then **Connect**. From then on, **Connect** in the toolbar is enough.

Choose the loudspeaker and microphone in **Option > Audio** (used from the next connect).
**Scope(MAIN)** opens the spectrum scope. **TRANSMIT** keys the radio, and a second click unkeys it.

## Radios

wfba2 talks to the radio's own network connection; no computer is needed at the radio.

**Tested on the author's own radios**

| Radio | Network connection | Notes |
|---|---|---|
| IC-7850, IC-7851 | Ethernet | the same radio in another finish; MAIN and SUB |
| IC-7760 | Ethernet | MAIN and SUB |
| IC-9700 | Ethernet | two bands, D-STAR |
| IC-705 | Wi-Fi only | D-STAR |
| IC-7110 | Wi-Fi only | MAIN and SUB, D-STAR; *Audio latency* 300 ms |
| Xiegu X6100 | wfserver or x6100_trx on the radio | |

**Should work, not tested**

| Radio | Network connection | Notes |
|---|---|---|
| IC-7610 | Ethernet | MAIN and SUB |
| IC-7300MK2 | Ethernet | |
| IC-905 | Ethernet | D-STAR |
| IC-R8600 | Ethernet | receiver only |

These have their rig file in the program, but nobody has reported on them yet. Older Icom radios
without a network connection (IC-7300, IC-7100, IC-7600, IC-9100 and others) can only be reached
through wfview's server program (wfserver) on a computer at the radio; that is not tested, except
with the X6100. The IC-7700 and IC-7800 are not supported.

## Digital voice: FreeDV RADE and D-STAR

- **FreeDV RADE is built in**, V1 and V2, receive and transmit, on every radio here that has SSB. No FreeDV program, sound card or cable is needed. Click **FreeDV** in the toolbar, choose V1 or V2, fill in the call sign and locator, and click **RECEIVE**. With **TX RADE** lit, TRANSMIT sends RADE. The station can also show on [FreeDV Reporter](https://qso.freedv.org).
- **D-STAR** is supported on every radio that has it: IC-705, IC-7110, IC-905 and IC-9700. The radio does the coding itself. **D-STAR** in the toolbar shows the stations heard and sets the route: CQ, repeater, reflector or call sign.

## If something does not work

- **It stays at connecting:** check the address, that Network Control is ON, and that no other remote program is connected.
- **The login is refused:** the ID and password are those of Network User1 on the radio, with capitals as typed there.
- **The sound drops out:** raise **Audio latency** in Connect Set, to 300 ms over Wi-Fi, or pick an Opus codec.
- **No modulation:** check the microphone in **Option > Audio** and the level in **MIC SET**. *Rig mic input* in Connect Set stays at "LAN while connected".
- **Over the internet:** forward UDP ports 50001, 50002 and 50003 in the router to the radio, and use the public address at **Server**. The home address of the radio can go in **Internal address**: it is tried when Server gives no answer. The radio does not encrypt its password, so use one for the radio alone.

To remove wfba2: `bin/install-desktop.sh --uninstall`, then delete the folder. The settings are in `~/.config/wfba2`.
Problems and questions: <https://github.com/roelandjansen/wfba2/issues>
