#!/usr/bin/env bash
set -euo pipefail

#
# make deploy: the release archive (make dist) unpacked into one fixed directory, the menu
# entry pointing at it and a launcher on the desktop, as a user who downloaded it would
# have it; for testing the archive on this machine in one step (2026-12-20: by hand it was
# dist, remove the old unpack, copy, untar, install-desktop, copy the launcher; copying only
# a new program over an old unpack left its rig files old: the IC-7110's HF attenuator
# steps were missing and ATT on SUB stuck)
#
#	DEPLOY_DIR/bin/wfba2, install-desktop.sh, share/..., INSTALL.md, VERSION
#
# The directory is replaced as a whole (rig files never left from an older one). It must be
# a deploy of before or not exist: anything else is refused, nothing is removed.
#
# tools/deploy.sh ARCHIVE DEPLOY_DIR
#

readonly C_ARCHIVE="${1:?archive}"
readonly C_DIR="${2:?deploy directory}"

G_STAGE=""

#
# Remove the unpack directory when it was not moved into place
#

cleanup() {
	if [[ -n "${G_STAGE}" && -d "${G_STAGE}" ]]; then
		rm -rf -- "${G_STAGE}"
	fi
}

trap cleanup EXIT

#
# A directory make deploy made (or an unpacked archive): bin/wfba2 and INSTALL.md
#

is_deploy() {
	local L_DIR="$1"

	[[ -x "${L_DIR}/bin/wfba2" && -f "${L_DIR}/INSTALL.md" ]]
}

#
# Older unpacked archives next to it (wfba2-<version>-linux-<arch>): named, not removed
#

note_old_unpacks() {
	local L_PARENT="$1"
	local L_OLD

	for L_OLD in "${L_PARENT}"/wfba2-*-linux-*; do
		if [[ -d "${L_OLD}" ]] && is_deploy "${L_OLD}"; then
			printf '%s\n' "note: an older unpacked archive, no longer used: ${L_OLD}"
		fi
	done
}

#
# Main
#

main() {
	local L_PARENT
	local L_NAME
	local L_NEW

	if [[ "${EUID}" -eq 0 ]]; then
		printf '%s\n' "error: run as the user who tests it, not as root" >&2
		exit 1
	fi
	if [[ ! -f "${C_ARCHIVE}" ]]; then
		printf '%s\n' "error: ${C_ARCHIVE} not found" >&2
		exit 1
	fi
	if [[ -e "${C_DIR}" ]] && ! is_deploy "${C_DIR}"; then
		printf '%s\n' "error: ${C_DIR} exists and is not a wfba2 deploy (no bin/wfba2, INSTALL.md); left alone" >&2
		exit 1
	fi

	L_PARENT="$(dirname -- "${C_DIR}")"
	mkdir -p -- "${L_PARENT}"
	L_NAME="$(basename -- "${C_ARCHIVE}" .tar.gz)"

	# Unpacked next to the target (same file system: the swap is a rename)
	G_STAGE="$(mktemp -d -p "${L_PARENT}" .wfba2-deploy.XXXXXX)"
	tar -xzf "${C_ARCHIVE}" -C "${G_STAGE}"
	L_NEW="${G_STAGE}/${L_NAME}"
	if ! is_deploy "${L_NEW}"; then
		printf '%s\n' "error: ${C_ARCHIVE} does not hold ${L_NAME}/bin/wfba2" >&2
		exit 1
	fi
	printf '%s\n' "${L_NAME}" > "${L_NEW}/VERSION"

	rm -rf -- "${C_DIR}"
	mv -- "${L_NEW}" "${C_DIR}"
	printf '%s\n' "deployed ${L_NAME} to ${C_DIR}"

	"${C_DIR}/bin/install-desktop.sh" --desktop
	note_old_unpacks "${L_PARENT}"
}

main
