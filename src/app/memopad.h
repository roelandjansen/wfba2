// SPDX-License-Identifier: GPL-3.0-or-later
//
// The memo pads behind MP-W / MP-R, kept by wfba2: the rigs have no CI-V command for
// their own. As on the rig: MP-W writes the frequency and mode to the newest pad (the
// oldest drops off when all are used; the same frequency and mode again only moves to
// the top), MP-R recalls the pads newest first, one older each press, round again
// after the oldest; a write starts MP-R at the newest again.
//

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define MEMOPAD_N		5	/* the rigs' default number of memo pads */
#define MEMOPAD_MODE_LEN	16

struct memopad_entry {
	bool used;
	uint64_t freq_hz;
	char mode[MEMOPAD_MODE_LEN];	/* the rig file's mode name, "" none */
	int data;			/* 0 off, 1-3 D1-D3 */
	int filter;			/* 1-3 */
};

struct memopad {
	struct memopad_entry pad[MEMOPAD_N];	/* [0] the newest */
	int next;				/* the pad the next MP-R recalls */
};

void memopad_init(struct memopad *m);
void memopad_write(struct memopad *m, uint64_t freq_hz, const char *mode, int data, int filter);

// The next pad to recall, NULL when none is written
const struct memopad_entry *memopad_read(struct memopad *m);
int memopad_count(const struct memopad *m);

// One pad as a settings line value ("14074000,USB,0,1") and back
void memopad_format(const struct memopad_entry *e, char *out, size_t size);
bool memopad_parse(const char *text, struct memopad_entry *out);
