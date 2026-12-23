#!/usr/bin/env bash
set -euo pipefail

#
# SDL2 built from source as a static library, for make static SDL2_SRC=build (2026-12-23).
# Distributions without a static libSDL2.a (openSUSE Tumbleweed: sdl2-compat, shared only)
# get one this way. SDL loads X11, Wayland, ALSA and PulseAudio itself when it starts
# (its *_SHARED options, on by default), so the program links against glibc alone and runs
# on whatever desktop the machine has. Needs cmake and the -devel headers of those
# libraries to build; no root.
#
# tools/sdl2-static.sh DIR    the tarball, its build and the install under DIR; prints the
#                             directory of the installed sdl2.pc
#

readonly C_VERSION="2.32.10"
readonly C_TARBALL="SDL2-${C_VERSION}.tar.gz"
readonly C_URL="https://github.com/libsdl-org/SDL/releases/download/release-${C_VERSION}/${C_TARBALL}"
# SHA-256 of the release tarball as downloaded 2026-12-23 (GitHub's own digest could not be
# fetched to compare); a change in it stops the build
readonly C_SHA256="5f5993c530f084535c65a6879e9b26ad441169b3e25d789d83287040a9ca5165"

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
		printf 'sdl2-static: fetching %s\n' "${C_URL}" >&2
		G_PARTIAL="$(mktemp -- "${L_DIR}/${C_TARBALL}.XXXXXX")"
		curl -sSfL -o "${G_PARTIAL}" "${C_URL}"
		mv -- "${G_PARTIAL}" "${L_FILE}"
		G_PARTIAL=""
	fi
	L_SUM="$(sha256sum -- "${L_FILE}" | cut -d ' ' -f 1)"
	if [[ "${L_SUM}" != "${C_SHA256}" ]]; then
		printf 'sdl2-static: %s has SHA-256 %s, expected %s\n' "${L_FILE}" "${L_SUM}" "${C_SHA256}" >&2
		exit 1
	fi
}

#
# Unpack, configure (static only, no tests), build and install into DIR/install
#

build() {
	local L_DIR="$1"
	local L_SRC="${L_DIR}/SDL2-${C_VERSION}"

	if [[ ! -d "${L_SRC}" ]]; then
		tar -xzf "${L_DIR}/${C_TARBALL}" -C "${L_DIR}"
	fi
	cmake -S "${L_SRC}" -B "${L_DIR}/build" -DCMAKE_BUILD_TYPE=Release \
		-DCMAKE_INSTALL_PREFIX="${L_DIR}/install" -DCMAKE_INSTALL_LIBDIR=lib \
		-DCMAKE_POSITION_INDEPENDENT_CODE=ON \
		-DSDL_STATIC=ON -DSDL_SHARED=OFF -DSDL_TEST=OFF -DSDL_TESTS=OFF >&2
	cmake --build "${L_DIR}/build" -j "$(nproc)" >&2
	cmake --install "${L_DIR}/build" >&2
}

#
# Main
#

main() {
	local L_DIR

	if [[ $# -ne 1 ]]; then
		printf '%s\n' "usage: tools/sdl2-static.sh DIR" >&2
		exit 2
	fi
	mkdir -p -- "$1"
	L_DIR="$(cd -- "$1" && pwd)"
	if [[ ! -f "${L_DIR}/install/lib/libSDL2.a" ]]; then
		fetch "${L_DIR}"
		build "${L_DIR}"
	fi
	printf '%s\n' "${L_DIR}/install/lib/pkgconfig"
}

main "$@"
