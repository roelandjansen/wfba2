#!/usr/bin/env bash
set -euo pipefail

#
# make install / make uninstall: the program, the rig files, the menu entry, the icon
# and the docs under PREFIX (default /usr/local), laid out as wfba2 looks for them
# (the rig files in <bin>/../share/wfba2/rigs):
#
#	PREFIX/bin/wfba2
#	PREFIX/share/wfba2/rigs/*.rig
#	PREFIX/share/applications/wfba2.desktop
#	PREFIX/share/icons/hicolor/*/apps/wfba2.*
#	PREFIX/share/doc/wfba2/README.md, LICENSE, licences/
#
# It does not elevate: for /usr/local run it as root yourself, or pick a PREFIX you
# can write (PREFIX=~/.local). DESTDIR stages it for packaging.
#
# tools/install.sh install PROGRAM APP_DIR PREFIX [DESTDIR]
# tools/install.sh uninstall PREFIX [DESTDIR]
#
# WFBA2_SDL2_LICENCE (make install-static): SDL2's licence file, installed in licences/
#

#
# The rig files wfba2 can use: Icom CI-V rigs, the Icom default and the X6100
#

copy_rigs() {
	local L_APP="$1"
	local L_DEST="$2"
	local L_RIG
	local L_NAME
	local L_COUNT=0

	for L_RIG in "${L_APP}"/rigs/*.rig; do
		L_NAME="$(basename -- "${L_RIG}")"
		case "${L_NAME}" in
		IC-*.rig | ID-*.rig | X6100.rig | DEFAULT-ICOM.rig)
			install -m 0644 -- "${L_RIG}" "${L_DEST}/"
			L_COUNT=$((L_COUNT + 1))
			;;
		*)
			;;
		esac
	done
	printf '%s\n' "${L_COUNT}"
}

#
# Let the menu and the icon theme see the change (only without DESTDIR; the tools are optional)
#

refresh() {
	local L_SHARE="$1"

	if command -v update-desktop-database > /dev/null 2>&1; then
		update-desktop-database -q -- "${L_SHARE}/applications" || true	# only a cache
	fi
	if command -v gtk-update-icon-cache > /dev/null 2>&1 && [[ -f "${L_SHARE}/icons/hicolor/index.theme" ]]; then
		gtk-update-icon-cache -q -t -- "${L_SHARE}/icons/hicolor" || true	# only a cache
	fi
}

#
# Install everything under DESTDIR/PREFIX
#

do_install() {
	local L_PROGRAM="$1"
	local L_APP="$2"
	local L_PREFIX="$3"
	local L_DESTDIR="${4:-}"
	local L_ROOT="${L_DESTDIR}${L_PREFIX}"
	local L_SHARE="${L_ROOT}/share"
	local L_ICON
	local L_REL
	local L_RIGS

	if [[ ! -x "${L_PROGRAM}" ]]; then
		printf '%s\n' "error: ${L_PROGRAM} not built" >&2
		exit 1
	fi
	install -d -m 0755 -- "${L_ROOT}/bin" "${L_SHARE}/wfba2/rigs" "${L_SHARE}/applications" \
		"${L_SHARE}/doc/wfba2/licences"
	install -s -m 0755 -- "${L_PROGRAM}" "${L_ROOT}/bin/wfba2"	# stripped (2026-12-23), as the archive
	L_RIGS="$(copy_rigs "${L_APP}" "${L_SHARE}/wfba2/rigs")"

	sed -e "s|^Exec=.*|Exec=${L_PREFIX}/bin/wfba2|" -- data/applications/wfba2.desktop > "${L_SHARE}/applications/wfba2.desktop"
	chmod 0644 -- "${L_SHARE}/applications/wfba2.desktop"
	while IFS= read -r L_ICON; do
		L_REL="${L_ICON#data/icons/hicolor/}"
		install -D -m 0644 -- "${L_ICON}" "${L_SHARE}/icons/hicolor/${L_REL}"
	done < <(find data/icons/hicolor -type f -name 'wfba2.*' | sort)

	install -m 0644 -- README.md LICENSE "${L_SHARE}/doc/wfba2/"
	install -m 0644 -- "${L_APP}/LICENSE" "${L_SHARE}/doc/wfba2/licences/libx6100_app-LICENSE"
	install -m 0644 -- "${L_APP}/third_party/lvgl/LICENCE.txt" "${L_SHARE}/doc/wfba2/licences/lvgl-LICENCE.txt"
	install -m 0644 -- "${L_APP}/third_party/opus/COPYING" "${L_SHARE}/doc/wfba2/licences/opus-COPYING"
	install -m 0644 -- "${L_APP}/third_party/adpcm/license.txt" "${L_SHARE}/doc/wfba2/licences/adpcm-xq-license.txt"
	# make install-static (2026-12-23): SDL2 is in the program, its licence with the others
	# rade_c (BSD 2-clause), in the program when built with RADE (2026-12-24)
	if [[ -f build/rade/install/LICENSE-freedv-backend.txt ]]; then	# the call sign text (rade_text)
		install -m 0644 -- build/rade/install/LICENSE-freedv-backend.txt "${L_SHARE}/doc/wfba2/licences/freedv-backend-LICENSE.txt"
	fi
	if [[ -f build/rade/install/LICENSE-rade_c.txt ]]; then
		install -m 0644 -- build/rade/install/LICENSE-rade_c.txt "${L_SHARE}/doc/wfba2/licences/rade_c-LICENSE.txt"
	fi
	# mbelib (ISC), in the program when built with it (2027-01-02)
	if [[ -f build/mbe/install/LICENSE-mbelib.txt ]]; then
		install -m 0644 -- build/mbe/install/LICENSE-mbelib.txt "${L_SHARE}/doc/wfba2/licences/mbelib-LICENSE.txt"
	fi
	if [[ -n "${WFBA2_SDL2_LICENCE:-}" ]]; then
		install -m 0644 -- "${WFBA2_SDL2_LICENCE}" "${L_SHARE}/doc/wfba2/licences/SDL2-LICENSE.txt"
	fi

	if [[ -z "${L_DESTDIR}" ]]; then
		refresh "${L_SHARE}"
	fi
	printf '%s\n' "installed ${L_ROOT}/bin/wfba2, ${L_RIGS} rig files in ${L_SHARE}/wfba2/rigs, menu entry and icon"
}

#
# Remove what do_install put under DESTDIR/PREFIX
#

do_uninstall() {
	local L_PREFIX="$1"
	local L_DESTDIR="${2:-}"
	local L_ROOT="${L_DESTDIR}${L_PREFIX}"
	local L_SHARE="${L_ROOT}/share"
	local L_FILE

	rm -f -- "${L_ROOT}/bin/wfba2" "${L_SHARE}/applications/wfba2.desktop"
	rm -rf -- "${L_SHARE}/wfba2" "${L_SHARE}/doc/wfba2"
	for L_FILE in "${L_SHARE}"/icons/hicolor/*/apps/wfba2.png "${L_SHARE}"/icons/hicolor/*/apps/wfba2.svg; do
		if [[ -f "${L_FILE}" ]]; then
			rm -f -- "${L_FILE}"
		fi
	done
	if [[ -z "${L_DESTDIR}" ]]; then
		refresh "${L_SHARE}"
	fi
	printf '%s\n' "removed wfba2 from ${L_ROOT}"
}

#
# Main
#

main() {
	case "${1:-}" in
	install)
		do_install "${2:?program}" "${3:?libx6100_app directory}" "${4:?prefix}" "${5:-}"
		;;
	uninstall)
		do_uninstall "${2:?prefix}" "${3:-}"
		;;
	*)
		printf '%s\n' "usage: $(basename -- "$0") install PROGRAM APP_DIR PREFIX [DESTDIR] | uninstall PREFIX [DESTDIR]" >&2
		exit 1
		;;
	esac
}

main "$@"
