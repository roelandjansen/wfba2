// SPDX-License-Identifier: GPL-3.0-or-later
//
// The D-STAR book: learned from UR / R1 / R2 (an IC-9700 trace's routes), newest first,
// moved to the front when used again, the oldest dropped, and through wfba2.conf's text
//

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app/dstar.h"

static int G_FAILS;

#define CHECK(cond) do { \
	if (!(cond)) { \
		fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
		G_FAILS++; \
	} \
} while (0)

static void test_learn(void)
{
	struct dstar_book b;
	char t[256];

	memset(&b, 0, sizeof(b));
	CHECK(dstar_learn(&b, "CQCQCQ  ", "PI1UTR B", "        "));		/* local CQ: the repeater */
	CHECK(!dstar_learn(&b, "CQCQCQ  ", "PI1UTR B", "PI1UTR G"));	/* nothing new */
	CHECK(dstar_learn(&b, "/PI1ALKB", "PI1UTR B", "PI1UTR G"));	/* another repeater */
	CHECK(b.n[DSTAR_RPT] == 2 && strcmp(b.e[DSTAR_RPT][0], "PI1ALK B") == 0);
	CHECK(dstar_learn(&b, "REF030CL", "PI1UTR B", "PI1UTR G"));
	CHECK(b.n[DSTAR_REF] == 1 && strcmp(b.e[DSTAR_REF][0], "REF030 C") == 0);
	CHECK(dstar_learn(&b, "PA3MET  ", "PI1UTR B", "PI1UTR G"));
	CHECK(b.n[DSTAR_CALL] == 1 && strcmp(b.e[DSTAR_CALL][0], "PA3MET  ") == 0);
	CHECK(!dstar_learn(&b, "       E", "PI1UTR B", "PI1UTR G"));	/* R1 went back to the front with REF030CL */
	CHECK(strcmp(b.e[DSTAR_RPT][0], "PI1UTR B") == 0 && b.n[DSTAR_RPT] == 2);

	// Full: the oldest goes
	for (int i = 0; i < DSTAR_BOOK_N + 2; i++) {
		char ref[16];

		snprintf(ref, sizeof(ref), "XLX%03d A", i);
		dstar_add(&b, DSTAR_REF, ref);
	}
	CHECK(b.n[DSTAR_REF] == DSTAR_BOOK_N);
	CHECK(strcmp(b.e[DSTAR_REF][0], "XLX013 A") == 0);

	// Through the text and back
	dstar_format(&b, DSTAR_RPT, t, sizeof(t));
	CHECK(strcmp(t, "PI1UTR B,PI1ALK B") == 0);
	memset(&b, 0, sizeof(b));
	dstar_parse(&b, DSTAR_RPT, "PI1UTR B,pi1alk b,,TOOLONGXX,PI1XYZ C");
	CHECK(b.n[DSTAR_RPT] == 3 && strcmp(b.e[DSTAR_RPT][1], "PI1ALK B") == 0 &&
		strcmp(b.e[DSTAR_RPT][2], "PI1XYZ C") == 0);
}

int main(void)
{
	test_learn();
	if (G_FAILS != 0) {
		fprintf(stderr, "test_dstar: %d failure(s)\n", G_FAILS);
		return EXIT_FAILURE;
	}
	printf("test_dstar: ok\n");
	return EXIT_SUCCESS;
}
