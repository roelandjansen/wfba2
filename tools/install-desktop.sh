#!/usr/bin/env bash
set -euo pipefail

#
# Add wfba2 to the desktop's application menu, for this user only (no root):
#
#	~/.local/share/applications/wfba2.desktop	(Exec = the program's absolute path)
#	~/.local/share/icons/hicolor/<size>/apps/wfba2.png, scalable/apps/wfba2.svg
#
# Works from the source tree (tools/install-desktop.sh, program build/release/wfba2)
# and from the release archive (bin/install-desktop.sh, program bin/wfba2).
#
# install-desktop.sh [PROGRAM]		install, PROGRAM overrides the default
# install-desktop.sh --desktop [PROGRAM]	the same, and a launcher on the desktop
# install-desktop.sh --uninstall	remove what install put there
#

C_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
readonly C_DIR
readonly C_DATA_HOME="${XDG_DATA_HOME:-${HOME}/.local/share}"
readonly C_APPS="${C_DATA_HOME}/applications"
readonly C_ICONS="${C_DATA_HOME}/icons/hicolor"

#
# The directory holding applications/ and icons/: data/ in the source tree, share/ in the archive
#

data_dir() {
	local L_DIR

	for L_DIR in "${C_DIR}/../data" "${C_DIR}/../share"; do
		if [[ -f "${L_DIR}/applications/wfba2.desktop" ]]; then
			(cd -- "${L_DIR}" && pwd)
			return 0
		fi
	done
	printf '%s\n' "error: wfba2.desktop not found next to ${C_DIR}" >&2
	return 1
}

#
# The program: the argument, else bin/wfba2 (archive), else build/release/wfba2 (source tree)
#

program() {
	local L_PROG="${1:-}"

	if [[ -z "${L_PROG}" ]]; then
		if [[ -x "${C_DIR}/wfba2" ]]; then
			L_PROG="${C_DIR}/wfba2"
		else
			L_PROG="${C_DIR}/../build/release/wfba2"
		fi
	fi
	if [[ ! -x "${L_PROG}" ]]; then
		printf '%s\n' "error: ${L_PROG} not found or not executable (make, or give the program's path)" >&2
		return 1
	fi
	printf '%s/%s\n' "$(cd -- "$(dirname -- "${L_PROG}")" && pwd)" "$(basename -- "${L_PROG}")"
}

#
# Let the menu and the icon theme see the change (the tools are optional)
#

refresh() {
	if command -v update-desktop-database > /dev/null 2>&1; then
		update-desktop-database -q -- "${C_APPS}" || true	# only a cache
	fi
	if command -v gtk-update-icon-cache > /dev/null 2>&1 && [[ -f "${C_ICONS}/index.theme" ]]; then
		gtk-update-icon-cache -q -t -- "${C_ICONS}" || true	# only a cache
	fi
}

#
# Install the desktop entry and the icons
#

install_desktop() {
	local L_DATA
	local L_PROG
	local L_ICON
	local L_REL

	L_DATA="$(data_dir)"
	L_PROG="$(program "${1:-}")"

	mkdir -p -- "${C_APPS}"
	sed -e "s|^Exec=.*|Exec=\"${L_PROG}\"|" -- "${L_DATA}/applications/wfba2.desktop" > "${C_APPS}/wfba2.desktop"
	chmod 0644 -- "${C_APPS}/wfba2.desktop"
	printf '%s\n' "installed ${C_APPS}/wfba2.desktop (Exec ${L_PROG})"

	while IFS= read -r L_ICON; do
		L_REL="${L_ICON#"${L_DATA}/icons/hicolor/"}"
		install -D -m 0644 -- "${L_ICON}" "${C_ICONS}/${L_REL}"
		printf '%s\n' "installed ${C_ICONS}/${L_REL}"
	done < <(find "${L_DATA}/icons/hicolor" -type f -name 'wfba2.*' | sort)
	refresh
}

#
# The desktop directory: xdg-user-dir DESKTOP, else ~/Desktop
#

desktop_dir() {
	local L_DESK=""

	if command -v xdg-user-dir > /dev/null 2>&1; then
		L_DESK="$(xdg-user-dir DESKTOP 2>/dev/null || true)"	# none set: ~/Desktop below
	fi
	if [[ -z "${L_DESK}" || "${L_DESK}" == "${HOME}" ]]; then
		L_DESK="${HOME}/Desktop"
	fi
	printf '%s\n' "${L_DESK}"
}

#
# A launcher on the desktop too (--desktop, 2026-12-20): a copy of the menu entry in the
# desktop directory, executable, and marked trusted where GNOME's gio is there, so a
# double click starts it without asking
#

install_launcher() {
	local L_DESK
	local L_FILE

	L_DESK="$(desktop_dir)"
	if [[ ! -d "${L_DESK}" ]]; then
		printf '%s\n' "note: no desktop directory ${L_DESK}: no launcher put there"
		return 0
	fi
	L_FILE="${L_DESK}/wfba2.desktop"
	install -m 0755 -- "${C_APPS}/wfba2.desktop" "${L_FILE}"
	if command -v gio > /dev/null 2>&1; then
		gio set -- "${L_FILE}" metadata::trusted true 2>/dev/null || true	# not every desktop has it
	fi
	printf '%s\n' "installed ${L_FILE}"
}

#
# Remove the desktop entry and the icons
#

uninstall_desktop() {
	local L_FILE

	rm -f -- "${C_APPS}/wfba2.desktop" "$(desktop_dir)/wfba2.desktop"
	for L_FILE in "${C_ICONS}"/*/apps/wfba2.png "${C_ICONS}"/*/apps/wfba2.svg; do
		if [[ -f "${L_FILE}" ]]; then
			rm -f -- "${L_FILE}"
		fi
	done
	refresh
	printf '%s\n' "removed wfba2 from ${C_APPS}, ${C_ICONS} and the desktop"
}

#
# Main
#

main() {
	if [[ "${EUID}" -eq 0 ]]; then
		printf '%s\n' "error: run as the user whose menu gets wfba2, not as root" >&2
		exit 1
	fi
	case "${1:-}" in
	--desktop)
		install_desktop "${2:-}"
		install_launcher
		;;
	--uninstall)
		uninstall_desktop
		;;
	-h | --help)
		printf '%s\n' "usage: $(basename -- "$0") [PROGRAM] | --desktop [PROGRAM] | --uninstall"
		;;
	*)
		install_desktop "${1:-}"
		;;
	esac
}

main "$@"
