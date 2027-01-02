#!/usr/bin/env bash
set -euo pipefail

#
# make dist: a tar.gz with the wfba2 program, the rig files it reads (Icom CI-V and the
# X6100; Kenwood and Yaesu left out) and the licences, laid out as wfba2 looks for them:
#
#	wfba2-<version>-linux-<arch>/bin/wfba2 (stripped), install-desktop.sh
#	wfba2-<version>-linux-<arch>/share/applications/wfba2.desktop
#	wfba2-<version>-linux-<arch>/share/icons/hicolor/*/apps/wfba2.*
#	wfba2-<version>-linux-<arch>/share/wfba2/rigs/*.rig
#	wfba2-<version>-linux-<arch>/share/doc/wfba2/README.md, LICENSE, licences/
#	wfba2-<version>-linux-<arch>/INSTALL.md
#
# tools/dist.sh PROGRAM APP_DIR OUT_DIR [SUFFIX [LICENCE]]
#
# SUFFIX (make dist-static, 2026-12-23: "-static") goes after the archive's name; LICENCE is
# one more file for licences/ (SDL2's, linked into the static program)
#

readonly C_PROGRAM="${1:?program}"
readonly C_APP="${2:?libx6100_app directory}"
readonly C_OUT="${3:?output directory}"
readonly C_SUFFIX="${4:-}"
readonly C_LICENCE="${5:-}"

G_STAGE=""

#
# Remove the staging directory
#

cleanup() {
	if [[ -n "${G_STAGE}" ]]; then
		rm -rf -- "${G_STAGE}"
	fi
}

trap cleanup EXIT

#
# The version: 0.1 on the tag v0.1, 0.1-3-gabc1234 three commits after it (2026-12-31), without
# a tag the commit; -dirty with changes, unknown outside git
#

version() {
	local L_VERSION

	if ! L_VERSION="$(git describe --tags --match 'v[0-9]*' --always --dirty 2>/dev/null)"; then
		L_VERSION="unknown"
	fi
	printf '%s\n' "${L_VERSION#v}"
}

#
# The rig files wfba2 can use: Icom CI-V rigs, the Icom default and the X6100
#

copy_rigs() {
	local L_DEST="$1"
	local L_RIG
	local L_NAME
	local L_COUNT=0

	for L_RIG in "${C_APP}"/rigs/*.rig; do
		L_NAME="$(basename -- "${L_RIG}")"
		case "${L_NAME}" in
		IC-*.rig | ID-*.rig | X6100.rig | DEFAULT-ICOM.rig)
			cp -- "${L_RIG}" "${L_DEST}/"
			L_COUNT=$((L_COUNT + 1))
			;;
		*)
			;;
		esac
	done
	printf '%s\n' "${L_COUNT}"
}

#
# The oldest glibc the program runs with, as " 2.31 or newer"; nothing where it cannot be told
#

glibc_needed() {
	local L_MIN

	# no objdump or no glibc symbols (macOS): nothing
	L_MIN="$(objdump -T "${C_PROGRAM}" 2>/dev/null | grep -oE 'GLIBC_[0-9.]+' | sort -uV | tail -n 1 || true)"
	if [[ -n "${L_MIN}" ]]; then
		printf ' %s or newer' "${L_MIN#GLIBC_}"
	fi
}

#
# INSTALL.md of the archive
#

write_install() {
	local L_FILE="$1"
	local L_NAME="$2"

	{
		printf '%s\n' "# ${L_NAME}" ""
		printf '%s\n' "wfba2: a Linux remote control client for Icom LAN radios in the style of RS-BA1 v2."
		printf '%s\n' "" "## Running" ""
		printf '%s\n' "Unpack anywhere and start \`bin/wfba2\`; it finds its rig files in"
		printf '%s\n' "\`share/wfba2/rigs\` next to it. The archive can stay where it is unpacked."
		printf '%s\n' "" '```bash' "bin/wfba2" '```' ""
		printf '%s\n' "## Menu entry and icon" ""
		printf '%s\n' "\`bin/install-desktop.sh\` adds wfba2 to the application menu of this user (no root):"
		printf '%s\n' "\`~/.local/share/applications/wfba2.desktop\`, pointing at this \`bin/wfba2\`, and the"
		printf '%s\n' "icon in \`~/.local/share/icons/hicolor\`; \`--desktop\` also a launcher on the desktop. Run it"
		printf '%s\n' "again after moving the directory;"
		printf '%s\n' "\`bin/install-desktop.sh --uninstall\` removes them all."
		printf '%s\n' "" '```bash' "bin/install-desktop.sh" '```' ""
		printf '%s\n' "## Requirements" ""
		printf '%s\n' "- Linux on $(uname -m), glibc$(glibc_needed)"
		if [[ "${C_SUFFIX}" == "-static" ]]; then
			printf '%s\n' "- A desktop: X11 or Wayland, with ALSA, PulseAudio or PipeWire for the sound. SDL2 is built in"
		else
			printf '%s\n' "- SDL2 (\`libsdl2-2.0-0\` on Debian / Ubuntu, \`SDL2\` on Fedora / openSUSE)"
		fi
		printf '%s\n' "" "## Settings" ""
		printf '%s\n' "\`~/.config/wfba2\`: \`connections.conf\` (mode 0600, it holds passwords) and"
		printf '%s\n' "\`wfba2.conf\`. See \`share/doc/wfba2/README.md\`."
	} > "${L_FILE}"
}

#
# Build the archive
#

main() {
	local L_VERSION
	local L_NAME
	local L_ROOT
	local L_RIGS

	if [[ ! -x "${C_PROGRAM}" ]]; then
		printf '%s\n' "error: ${C_PROGRAM} not built" >&2
		exit 1
	fi
	L_VERSION="$(version)"
	L_NAME="wfba2-${L_VERSION}-linux-$(uname -m)${C_SUFFIX}"
	G_STAGE="$(mktemp -d)"
	L_ROOT="${G_STAGE}/${L_NAME}"

	mkdir -p -- "${L_ROOT}/bin" "${L_ROOT}/share/wfba2/rigs" "${L_ROOT}/share/doc/wfba2/licences"
	install -m 0755 -- "${C_PROGRAM}" "${L_ROOT}/bin/wfba2"
	strip "${L_ROOT}/bin/wfba2"	# 2026-12-23: the archive stripped; the build keeps its debug info (no --: macOS strip)
	install -m 0755 -- tools/install-desktop.sh "${L_ROOT}/bin/install-desktop.sh"
	cp -R -- data/applications data/icons "${L_ROOT}/share/"
	L_RIGS="$(copy_rigs "${L_ROOT}/share/wfba2/rigs")"

	cp -- README.md LICENSE "${L_ROOT}/share/doc/wfba2/"
	cp -- "${C_APP}/LICENSE" "${L_ROOT}/share/doc/wfba2/licences/libx6100_app-LICENSE"
	cp -- "${C_APP}/third_party/lvgl/LICENCE.txt" "${L_ROOT}/share/doc/wfba2/licences/lvgl-LICENCE.txt"
	cp -- "${C_APP}/third_party/opus/COPYING" "${L_ROOT}/share/doc/wfba2/licences/opus-COPYING"
	cp -- "${C_APP}/third_party/adpcm/license.txt" "${L_ROOT}/share/doc/wfba2/licences/adpcm-xq-license.txt"
	cp -- src/ui/ui_font_mono-LICENCE.txt "${L_ROOT}/share/doc/wfba2/licences/dejavu-LICENCE.txt"
	cp -- src/ui/ui_font_ttf-LICENCE.txt "${L_ROOT}/share/doc/wfba2/licences/montserrat-fontawesome-LICENCE.txt"
	# rade_c (BSD 2-clause), in the program when built with RADE (2026-12-24)
	if [[ -f build/rade/install/LICENSE-freedv-backend.txt ]]; then	# the call sign text (rade_text)
		cp -- build/rade/install/LICENSE-freedv-backend.txt "${L_ROOT}/share/doc/wfba2/licences/freedv-backend-LICENSE.txt"
	fi
	if [[ -f build/rade/install/LICENSE-rade_c.txt ]]; then
		cp -- build/rade/install/LICENSE-rade_c.txt "${L_ROOT}/share/doc/wfba2/licences/rade_c-LICENSE.txt"
	fi
	# mbelib (ISC), in the program when built with it (2027-01-02)
	if [[ -f build/mbe/install/LICENSE-mbelib.txt ]]; then
		cp -- build/mbe/install/LICENSE-mbelib.txt "${L_ROOT}/share/doc/wfba2/licences/mbelib-LICENSE.txt"
	fi
	if [[ -n "${C_LICENCE}" ]]; then
		cp -- "${C_LICENCE}" "${L_ROOT}/share/doc/wfba2/licences/SDL2-LICENSE.txt"
	fi
	write_install "${L_ROOT}/INSTALL.md" "${L_NAME}"

	mkdir -p -- "${C_OUT}"
	tar --owner=0 --group=0 --numeric-owner -czf "${C_OUT}/${L_NAME}.tar.gz" -C "${G_STAGE}" -- "${L_NAME}"
	printf '%s\n' "${L_NAME}.tar.gz" > "${C_OUT}/LATEST"	# for make deploy
	printf '%s\n' "wrote ${C_OUT}/${L_NAME}.tar.gz (${L_RIGS} rig files)"
}

main
