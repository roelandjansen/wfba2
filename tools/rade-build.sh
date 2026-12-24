#!/usr/bin/env bash
set -euo pipefail

#
# RADE, FreeDV's neural speech codec, built from source for wfba2's FreeDV receiver
# (2026-12-24): rade_c (github.com/freedv/rade_c, BSD 2-clause), which builds its own copy
# of Opus 1.6.1 (downloads.xiph.org, checked by rade_c against its SHA-256) for the
# vocoders. Static archives, linked into wfba2: no librade.so to ship. Needs cmake; no root.
#
# tools/rade-build.sh DIR    the tarball, its build and the archives under DIR; prints the
#                            directory holding include/rade, librade_internal.a, libopus.a
#

readonly C_VERSION="2.0.0"
readonly C_TARBALL="rade_c-${C_VERSION}.tar.gz"
readonly C_URL="https://github.com/freedv/rade_c/archive/refs/tags/v${C_VERSION}.tar.gz"
# SHA-256 of the v2.0.0 tag archive as downloaded 2026-12-24; a change in it stops the build
readonly C_SHA256="6f7a31785bef33cd1bc2a19d3ccc7ecdaa625330b535d1d1ef065551694bb28e"

G_PARTIAL=""

#
# Remove a download that did not finish
#

cleanup() {
	if [[ -n "${G_PARTIAL}" ]]; then
		rm -f -- "${G_PARTIAL}"
	fi
}
trap cleanup EXIT

#
# The tarball in DIR, fetched once and checked against C_SHA256
#

fetch() {
	local L_DIR="$1"
	local L_FILE="${L_DIR}/${C_TARBALL}"
	local L_SUM

	if [[ ! -f "${L_FILE}" ]]; then
		printf 'rade-build: fetching %s\n' "${C_URL}" >&2
		G_PARTIAL="$(mktemp -- "${L_DIR}/${C_TARBALL}.XXXXXX")"
		curl -sSfL -o "${G_PARTIAL}" "${C_URL}"
		mv -- "${G_PARTIAL}" "${L_FILE}"
		G_PARTIAL=""
	fi
	L_SUM="$(sha256sum -- "${L_FILE}" | cut -d ' ' -f 1)"
	if [[ "${L_SUM}" != "${C_SHA256}" ]]; then
		printf 'rade-build: %s has SHA-256 %s, expected %s\n' "${L_FILE}" "${L_SUM}" "${C_SHA256}" >&2
		exit 1
	fi
}

#
# Unpack, configure, build the static rade_internal target (and Opus with it), then gather
# the headers and archives into DIR/install
#

build() {
	local L_DIR="$1"
	local L_SRC="${L_DIR}/rade_c-${C_VERSION}"
	local L_OUT="${L_DIR}/install"
	local L_OPUS

	if [[ ! -d "${L_SRC}" ]]; then
		tar -xzf "${L_DIR}/${C_TARBALL}" -C "${L_DIR}"
	fi
	cmake -S "${L_SRC}" -B "${L_DIR}/build" -DCMAKE_BUILD_TYPE=Release \
		-DCMAKE_POSITION_INDEPENDENT_CODE=ON >&2
	cmake --build "${L_DIR}/build" --target rade_internal -j "$(nproc)" >&2

	L_OPUS="$(find "${L_DIR}/build" -name 'libopus.a' -print -quit)"
	if [[ -z "${L_OPUS}" ]]; then
		printf '%s\n' "rade-build: libopus.a not found in the build" >&2
		exit 1
	fi
	mkdir -p -- "${L_OUT}/include/rade" "${L_OUT}/lib"
	cp -- "${L_SRC}/src/rade_api.h" "${L_SRC}/src/rade_speech.h" "${L_OUT}/include/rade/"
	cp -- "$(find "${L_DIR}/build" -name 'librade_internal.a' -print -quit)" "${L_OUT}/lib/"
	cp -- "${L_OPUS}" "${L_OUT}/lib/"
	cp -- "${L_SRC}/LICENSE" "${L_OUT}/LICENSE-rade_c.txt"
}

#
# Main
#

main() {
	local L_DIR

	if [[ $# -ne 1 ]]; then
		printf '%s\n' "usage: tools/rade-build.sh DIR" >&2
		exit 2
	fi
	mkdir -p -- "$1"
	L_DIR="$(cd -- "$1" && pwd)"
	if [[ ! -f "${L_DIR}/install/lib/librade_internal.a" ]]; then
		fetch "${L_DIR}"
		build "${L_DIR}"
	fi
	printf '%s\n' "${L_DIR}/install"
}

main "$@"
