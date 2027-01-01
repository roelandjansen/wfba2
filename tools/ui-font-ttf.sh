#!/usr/bin/env bash
#
# ui-font-ttf.sh: writes src/ui/ui_font_ttf.c, the outline fonts ui_hidpi.c draws text with on
# a screen or window of more than one pixel per point (2027-01-01): the fonts of LVGL's
# built-in Montserrat and wfba2's ui_font_mono, the same versions, cut down to the same
# characters. Only needed again when those characters change; the result is in git.
#
# Needs: curl, node and npm (npm package subset-font), od, awk
#
# Usage: tools/ui-font-ttf.sh
#
set -euo pipefail

readonly C_LVGL="https://raw.githubusercontent.com/lvgl/lvgl/v9.2.2/scripts/built_in_font"
readonly C_OUT="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)/src/ui/ui_font_ttf.c"

# The characters of the built-in fonts ("Opts:" in lv_font_montserrat_14.c)
readonly C_TEXT="0x20-0x7E 0xB0 0x2022"
readonly C_TEXT_MONO="0x20-0x7E 0xB0"
readonly C_ICONS="61441 61448 61451 61452 61453 61457 61459 61461 61465 61468 61473 61478 61479 61480 \
61502 61507 61512 61515 61516 61517 61521 61522 61523 61524 61543 61544 61550 61552 61553 61556 61559 \
61560 61561 61563 61587 61589 61636 61637 61639 61641 61664 61671 61674 61683 61724 61732 61787 61931 \
62016 62017 62018 62019 62020 62087 62099 62212 62189 62810 63426 63650"

G_TMP="$(mktemp -d)"
trap 'rm -rf -- "${G_TMP}"' EXIT

#
# Cut a font down to the characters given: subset IN OUT CHARACTERS
#

subset() {
	local L_IN="$1"
	local L_OUT="$2"
	local L_CHARS="$3"

	(cd -- "${G_TMP}" && node cut.js "${L_IN}" "${L_OUT}" "${L_CHARS}")
}

#
# One font as a C array: c_array NAME FILE
#

c_array() {
	local L_NAME="$1"
	local L_FILE="$2"

	printf '\nconst unsigned char %s[] = {\n' "${L_NAME}"
	od -An -v -tu1 -w24 -- "${L_FILE}" | awk '{ printf "\t"; for (i = 1; i <= NF; i++) printf "%d,", $i; printf "\n" }'
	printf '};\nconst unsigned int %s_len = sizeof(%s);\n' "${L_NAME}" "${L_NAME}"
}

cat > "${G_TMP}/cut.js" <<'JS'
const fs = require('fs');
const subsetFont = require('subset-font');
const [, , input, output, chars] = process.argv;
let text = '';
for (const part of chars.trim().split(/\s+/)) {
	const [a, b] = part.split('-').map(Number);
	for (let c = a; c <= (b || a); c++)
		text += String.fromCodePoint(c);
}
// Only the tables with the outlines and widths: kerning comes from LVGL's built-in font
// (stb_truetype in LVGL 9.2.2 does not find it here), hinting is not used
function strip(font) {
	const keep = ['CFF ', 'OS/2', 'cmap', 'glyf', 'head', 'hhea', 'hmtx', 'loca', 'maxp'];
	const tables = [];
	for (let i = 0; i < font.readUInt16BE(4); i++) {
		const at = 12 + 16 * i;
		const tag = font.toString('latin1', at, at + 4);
		const start = font.readUInt32BE(at + 8);
		if (keep.includes(tag))
			tables.push({ tag, sum: font.readUInt32BE(at + 4), data: font.subarray(start, start + font.readUInt32BE(at + 12)) });
	}
	const head = Buffer.alloc(12 + 16 * tables.length);
	font.copy(head, 0, 0, 4);
	head.writeUInt16BE(tables.length, 4);
	const parts = [head];
	let pos = head.length;
	tables.forEach((t, i) => {
		head.write(t.tag, 12 + 16 * i, 'latin1');
		head.writeUInt32BE(t.sum, 16 + 16 * i);
		head.writeUInt32BE(pos, 20 + 16 * i);
		head.writeUInt32BE(t.data.length, 24 + 16 * i);
		const pad = Buffer.alloc((4 - t.data.length % 4) % 4);
		parts.push(t.data, pad);
		pos += t.data.length + pad.length;
	});
	return Buffer.concat(parts);
}
subsetFont(fs.readFileSync(input), text, { targetFormat: 'sfnt' }).then((buf) => fs.writeFileSync(output, strip(Buffer.from(buf))));
JS

(cd -- "${G_TMP}" && npm init -y >/dev/null && npm install --silent subset-font@2 dejavu-fonts-ttf@2 >/dev/null)
curl -sSfL -o "${G_TMP}/montserrat.ttf" -- "${C_LVGL}/Montserrat-Medium.ttf"
curl -sSfL -o "${G_TMP}/icons.woff" -- "${C_LVGL}/FontAwesome5-Solid+Brands+Regular.woff"

subset montserrat.ttf ui_ttf_text "${C_TEXT}"
subset icons.woff ui_ttf_icons "${C_ICONS}"
subset node_modules/dejavu-fonts-ttf/ttf/DejaVuSansMono.ttf ui_ttf_mono "${C_TEXT_MONO}"

{
	printf '%s\n' '// SPDX-License-Identifier: OFL-1.1 AND LicenseRef-Bitstream-Vera'
	printf '%s\n' '// Written by tools/ui-font-ttf.sh, do not edit. Outline fonts for ui_hidpi.c, cut down to the'
	printf '%s\n' '// characters wfba2 uses: Montserrat Medium (Copyright The Montserrat Project Authors, SIL Open'
	printf '%s\n' '// Font License 1.1), Font Awesome 5 Free (Copyright Fonticons, Inc., SIL Open Font License 1.1),'
	printf '%s\n' '// see ui_font_ttf-LICENCE.txt; DejaVu Sans Mono, see ui_font_mono-LICENCE.txt'
	printf '\n%s\n' '#include "ui/ui_font_ttf.h"'
	c_array ui_ttf_text "${G_TMP}/ui_ttf_text"
	c_array ui_ttf_icons "${G_TMP}/ui_ttf_icons"
	c_array ui_ttf_mono "${G_TMP}/ui_ttf_mono"
} > "${C_OUT}"
ls -l -- "${G_TMP}"/ui_ttf_* "${C_OUT}"
