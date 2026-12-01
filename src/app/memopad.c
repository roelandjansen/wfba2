// SPDX-License-Identifier: GPL-3.0-or-later
//
// The memo pads behind MP-W / MP-R. See memopad.h.
//

#include "app/memopad.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void memopad_init(struct memopad *m)
{
	memset(m, 0, sizeof(*m));
}

int memopad_count(const struct memopad *m)
{
	int n = 0;

	while (n < MEMOPAD_N && m->pad[n].used)
		n++;
	return n;
}

static bool same(const struct memopad_entry *e, uint64_t freq_hz, const char *mode, int data)
{
	return e->used && e->freq_hz == freq_hz && e->data == data && strcmp(e->mode, mode) == 0;
}

void memopad_write(struct memopad *m, uint64_t freq_hz, const char *mode, int data, int filter)
{
	struct memopad_entry e;
	int from = MEMOPAD_N - 1;	/* the slot the others move down into: the oldest */

	if (freq_hz == 0)
		return;
	if (mode == NULL)
		mode = "";

	// The same frequency and mode already on a pad: that pad moves to the top
	for (int i = 0; i < MEMOPAD_N; i++) {
		if (same(&m->pad[i], freq_hz, mode, data)) {
			from = i;
			break;
		}
	}

	memset(&e, 0, sizeof(e));
	e.used = true;
	e.freq_hz = freq_hz;
	snprintf(e.mode, sizeof(e.mode), "%s", mode);
	e.data = data;
	e.filter = filter;
	memmove(&m->pad[1], &m->pad[0], (size_t)from * sizeof(m->pad[0]));
	m->pad[0] = e;
	m->next = 0;
}

const struct memopad_entry *memopad_read(struct memopad *m)
{
	const int n = memopad_count(m);
	const struct memopad_entry *e;

	if (n == 0)
		return NULL;
	if (m->next >= n)
		m->next = 0;
	e = &m->pad[m->next];
	m->next = (m->next + 1) % n;
	return e;
}

void memopad_format(const struct memopad_entry *e, char *out, size_t size)
{
	if (!e->used) {
		snprintf(out, size, "%s", "");
		return;
	}
	snprintf(out, size, "%" PRIu64 ",%s,%d,%d", e->freq_hz, e->mode, e->data, e->filter);
}

bool memopad_parse(const char *text, struct memopad_entry *out)
{
	char mode[MEMOPAD_MODE_LEN];
	unsigned long long hz;
	int data;
	int filter;
	int used = 0;

	memset(out, 0, sizeof(*out));
	if (sscanf(text, "%llu,%15[^,],%d,%d%n", &hz, mode, &data, &filter, &used) != 4 || text[used] != '\0')
		return false;
	if (hz == 0 || data < 0 || data > 3 || filter < 0 || filter > 3)
		return false;
	out->used = true;
	out->freq_hz = (uint64_t)hz;
	snprintf(out->mode, sizeof(out->mode), "%s", mode);
	out->data = data;
	out->filter = filter;
	return true;
}
