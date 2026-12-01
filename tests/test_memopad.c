// SPDX-License-Identifier: GPL-3.0-or-later
//
// The memo pads behind MP-W / MP-R, and their settings lines.
//

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "app/memopad.h"
#include "app/prefs.h"

static int G_FAILS;

#define CHECK(cond) do { \
	if (!(cond)) { \
		fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
		G_FAILS++; \
	} \
} while (0)

static void test_write_read(void)
{
	struct memopad m;
	const struct memopad_entry *e;

	memopad_init(&m);
	CHECK(memopad_read(&m) == NULL);
	CHECK(memopad_count(&m) == 0);

	// Newest first, one older each MP-R, round again after the oldest
	memopad_write(&m, 14074000, "USB", 1, 1);
	memopad_write(&m, 7030000, "CW", 0, 2);
	memopad_write(&m, 3700000, "LSB", 0, 1);
	CHECK(memopad_count(&m) == 3);
	e = memopad_read(&m);
	CHECK(e != NULL && e->freq_hz == 3700000 && strcmp(e->mode, "LSB") == 0);
	e = memopad_read(&m);
	CHECK(e != NULL && e->freq_hz == 7030000 && strcmp(e->mode, "CW") == 0 && e->filter == 2);
	e = memopad_read(&m);
	CHECK(e != NULL && e->freq_hz == 14074000 && e->data == 1);
	e = memopad_read(&m);
	CHECK(e != NULL && e->freq_hz == 3700000);

	// A write starts MP-R at the newest again; the same frequency and mode moves up
	memopad_write(&m, 7030000, "CW", 0, 2);
	CHECK(memopad_count(&m) == 3);
	CHECK(m.pad[0].freq_hz == 7030000 && m.pad[1].freq_hz == 3700000 && m.pad[2].freq_hz == 14074000);
	e = memopad_read(&m);
	CHECK(e != NULL && e->freq_hz == 7030000);

	// The same frequency in another mode is another pad
	memopad_write(&m, 7030000, "CW-R", 0, 2);
	CHECK(memopad_count(&m) == 4);

	// All pads used: the oldest drops off
	memopad_write(&m, 21074000, "USB", 1, 1);
	memopad_write(&m, 28074000, "USB", 1, 1);
	CHECK(memopad_count(&m) == MEMOPAD_N);
	CHECK(m.pad[0].freq_hz == 28074000 && m.pad[MEMOPAD_N - 1].freq_hz == 3700000);

	// No frequency: nothing written
	memopad_write(&m, 0, "USB", 0, 1);
	CHECK(m.pad[0].freq_hz == 28074000);
}

static void test_text(void)
{
	struct memopad_entry e;
	struct memopad_entry back;
	char t[64];

	memset(&e, 0, sizeof(e));
	e.used = true;
	e.freq_hz = 1296100000;
	snprintf(e.mode, sizeof(e.mode), "%s", "USB");
	e.data = 0;
	e.filter = 2;
	memopad_format(&e, t, sizeof(t));
	CHECK(strcmp(t, "1296100000,USB,0,2") == 0);
	CHECK(memopad_parse(t, &back) && back.freq_hz == 1296100000 && strcmp(back.mode, "USB") == 0 &&
		back.data == 0 && back.filter == 2);
	CHECK(!memopad_parse("0,USB,0,1", &back));
	CHECK(!memopad_parse("14074000,USB,4,1", &back));
	CHECK(!memopad_parse("14074000,USB,0", &back));
	CHECK(!memopad_parse("14074000,USB,0,1,x", &back));
}

static void test_prefs(void)
{
	char path[] = "/tmp/test_memopad_XXXXXX";
	const int fd = mkstemp(path);
	struct prefs p;
	struct prefs q;

	CHECK(fd >= 0);
	if (fd < 0)
		return;
	close(fd);
	prefs_init(&p);
	CHECK(memopad_count(&p.memopad) == 0);
	memopad_write(&p.memopad, 14074000, "USB", 1, 1);
	memopad_write(&p.memopad, 3700000, "LSB", 0, 2);
	CHECK(prefs_save(&p, path) == 0);
	prefs_init(&q);
	CHECK(prefs_load(&q, path) == 0);
	CHECK(memopad_count(&q.memopad) == 2);
	CHECK(q.memopad.pad[0].freq_hz == 3700000 && strcmp(q.memopad.pad[0].mode, "LSB") == 0 &&
		q.memopad.pad[0].filter == 2);
	CHECK(q.memopad.pad[1].freq_hz == 14074000 && q.memopad.pad[1].data == 1);
	unlink(path);
}

int main(void)
{
	test_write_read();
	test_text();
	test_prefs();
	if (G_FAILS != 0) {
		fprintf(stderr, "test_memopad: %d failure(s)\n", G_FAILS);
		return 1;
	}
	printf("test_memopad: ok\n");
	return 0;
}
