// SPDX-License-Identifier: GPL-3.0-or-later
//
// The D-STAR book: repeaters, reflectors and calls learned from what the rig transmits
// with (UR / R1 / R2, libx6100_app additions 63 / 64), newest first, kept in wfba2.conf
// ("dstar_rpt=PI1UTR B,PI1ALK B", ...). Routes the rig itself set (its DR mode) and the
// ones picked in wfba2 both land here, so the D-STAR window offers them again.
//

#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "core/dv.h"

#define DSTAR_BOOK_N	12		/* entries per list */

enum dstar_list {
	DSTAR_RPT,		/* repeaters with their module: "PI1ALK B" (the local ones too) */
	DSTAR_REF,		/* reflectors with their module: "REF030 C" */
	DSTAR_CALL,		/* calls: "PA3MET  " */
	DSTAR_LISTS
};

struct dstar_book {
	char e[DSTAR_LISTS][DSTAR_BOOK_N][DV_FIELD + 1];
	int n[DSTAR_LISTS];
};

//
// Learning
//

// An entry to the front of a list (moved there if it is in it already, the oldest
// dropped when the list is full); false when it was at the front already or is empty
bool dstar_add(struct dstar_book *b, enum dstar_list list, const char *entry);

// What the rig transmits with: R1 to the repeaters, the route's target to its list. True
// when the book changed
bool dstar_learn(struct dstar_book *b, const char *ur, const char *r1, const char *r2);

//
// wfba2.conf: one list as "PI1UTR B,PI1ALK B" (into out, size bytes), and back
//

void dstar_format(const struct dstar_book *b, enum dstar_list list, char *out, size_t size);
void dstar_parse(struct dstar_book *b, enum dstar_list list, const char *text);
