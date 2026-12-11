// SPDX-License-Identifier: GPL-3.0-or-later
//
// The memory editor: insert, delete, move, what changed, and the write back order
//

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app/memedit.h"

static int G_FAILS;

#define CHECK(cond) do { \
	if (!(cond)) { \
		fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
		G_FAILS++; \
	} \
} while (0)

// Channels 1-6: 1-4 used (raw[2] is the channel), 5-6 empty; 0 not read
static bool G_UNREAD;

static bool get(int channel, struct radio_memory *out)
{
	memset(out, 0, sizeof(*out));
	if (G_UNREAD && channel == 3)
		return false;
	out->valid = true;
	out->channel = channel;
	out->empty = channel >= 5;
	out->raw[0] = 0x00;
	out->raw[1] = (uint8_t)channel;
	out->raw[2] = out->empty ? 0xff : 0x00;
	out->raw_len = out->empty ? 3 : 10;
	snprintf(out->name, sizeof(out->name), "CH%d", channel);
	return true;
}

// The channels shown, as their original numbers (0 empty)
static void shown(const struct memedit *e, int *out)
{
	for (int i = 0; i < e->count; i++) {
		const struct radio_memory *m = memedit_shown(e, i);

		out[i] = m->empty ? 0 : m->channel;
	}
}

static void test_edit(void)
{
	struct memedit e;
	int s[6];
	const uint8_t *raw;
	size_t len;

	G_UNREAD = true;
	CHECK(!memedit_begin(&e, 1, 6, get) && !e.active);	/* READ ALL first */
	G_UNREAD = false;
	CHECK(memedit_begin(&e, 1, 6, get));
	CHECK(memedit_pending(&e) == 0);

	// Insert at 2 (channel 2): 1 _ 2 3 4 _
	CHECK(memedit_insert(&e, 1));
	shown(&e, s);
	CHECK(s[0] == 1 && s[1] == 0 && s[2] == 2 && s[3] == 3 && s[4] == 4 && s[5] == 0);
	CHECK(memedit_pending(&e) == 4);	/* 2, 3, 4, 5 changed; 6 empty as before */

	// Another two: the last is used then, no more
	CHECK(memedit_insert(&e, 0));
	shown(&e, s);
	CHECK(s[0] == 0 && s[1] == 1 && s[5] == 4);
	CHECK(!memedit_insert(&e, 0));

	// Delete the first empty one, move channel 4 up twice
	CHECK(memedit_delete(&e, 0));
	shown(&e, s);
	CHECK(s[0] == 1 && s[1] == 0 && s[2] == 2 && s[4] == 4 && s[5] == 0);
	CHECK(memedit_move(&e, 4, -1) == 3);
	CHECK(memedit_move(&e, 3, -1) == 2);
	shown(&e, s);
	CHECK(s[0] == 1 && s[1] == 0 && s[2] == 4 && s[3] == 2 && s[4] == 3 && s[5] == 0);
	CHECK(memedit_move(&e, 0, -1) == 0);	/* at the top already */

	// Write back: channels 2 (clear), 3 (4's), 4 (2's), 5 (3's); 1 and 6 unchanged
	memedit_write_start(&e);
	CHECK(memedit_write_next(&e, &raw, &len) == 2 && raw == NULL);
	CHECK(memedit_write_next(&e, &raw, &len) == 3 && raw != NULL && raw[1] == 4 && len == 10);
	CHECK(memedit_write_next(&e, &raw, &len) == 4 && raw[1] == 2);
	CHECK(memedit_write_next(&e, &raw, &len) == 5 && raw[1] == 3);
	CHECK(memedit_write_next(&e, &raw, &len) == -1);
	memedit_end(&e);
	CHECK(!e.active);
}

int main(void)
{
	test_edit();
	if (G_FAILS != 0) {
		fprintf(stderr, "test_memedit: %d failure(s)\n", G_FAILS);
		return EXIT_FAILURE;
	}
	printf("test_memedit: ok\n");
	return EXIT_SUCCESS;
}
