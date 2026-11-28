// SPDX-License-Identifier: GPL-3.0-or-later
//
// wfba2's settings file: defaults, a round trip, bad lines skipped.
//

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "app/prefs.h"

static int G_FAILS;

#define CHECK(cond) do { \
	if (!(cond)) { \
		fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
		G_FAILS++; \
	} \
} while (0)

int main(void)
{
	char dir[] = "/tmp/wfba2-prefs-XXXXXX";
	char path[256];
	struct prefs p;
	struct prefs q;
	struct stat sb;
	FILE *f;

	if (mkdtemp(dir) == NULL)
		return EXIT_FAILURE;
	snprintf(path, sizeof(path), "%s/wfba2.conf", dir);

	//
	// Defaults; no file yet is no error
	//
	prefs_init(&p);
	CHECK(strcmp(p.keyer[0], "CQ CQ CQ DE") == 0);
	CHECK(p.keyer[7][0] == '\0');
	CHECK(!p.win[PREFS_WIN_MAIN].valid);
	CHECK(prefs_load(&p, path) == 0);

	//
	// Round trip, mode 0600
	//
	snprintf(p.keyer[2], sizeof(p.keyer[2]), "%s", "TU 73 = GL");
	p.win[PREFS_WIN_MAIN] = (struct prefs_win){ true, 40, 30, false };
	p.win[PREFS_WIN_SCOPE_SUB] = (struct prefs_win){ true, 1150, 470, true };
	CHECK(prefs_save(&p, path) == 0);
	CHECK(stat(path, &sb) == 0 && (sb.st_mode & 0777) == 0600);
	prefs_init(&q);
	CHECK(prefs_load(&q, path) == 0);
	CHECK(strcmp(q.keyer[2], "TU 73 = GL") == 0);
	CHECK(strcmp(q.keyer[0], "CQ CQ CQ DE") == 0);
	CHECK(q.win[PREFS_WIN_MAIN].valid && q.win[PREFS_WIN_MAIN].x == 40 && q.win[PREFS_WIN_MAIN].y == 30);
	CHECK(q.win[PREFS_WIN_SCOPE_SUB].valid && q.win[PREFS_WIN_SCOPE_SUB].open);
	CHECK(q.win[PREFS_WIN_SCOPE_SUB].x == 1150 && q.win[PREFS_WIN_SCOPE_SUB].y == 470);
	CHECK(!q.win[PREFS_WIN_SCOPE_MAIN].valid);

	//
	// Bad and unknown lines are skipped, a keyer text past 70 characters cut
	//
	f = fopen(path, "w");
	if (f != NULL) {
		fprintf(f, "# comment\nnonsense\nscope_main=abc\nkeyer9=lost\nkeyer0=lost\nfuture=1\n");
		fprintf(f, "keyer1=%s\n", "0123456789012345678901234567890123456789012345678901234567890123456789XYZ");
		fclose(f);
	}
	prefs_init(&q);
	CHECK(prefs_load(&q, path) == 0);
	CHECK(!q.win[PREFS_WIN_SCOPE_MAIN].valid);
	CHECK(strlen(q.keyer[0]) == 70);
	CHECK(strcmp(q.keyer[1], "599 TU") == 0);

	unlink(path);
	rmdir(dir);
	if (G_FAILS != 0) {
		fprintf(stderr, "test_prefs: %d failed\n", G_FAILS);
		return EXIT_FAILURE;
	}
	printf("test_prefs: ok\n");
	return EXIT_SUCCESS;
}
