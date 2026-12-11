// SPDX-License-Identifier: GPL-3.0-or-later
//
// The memory editor. See memedit.h.
//

#include "app/memedit.h"

#include <string.h>

static const struct radio_memory C_EMPTY = { .valid = true, .empty = true };

bool memedit_begin(struct memedit *e, int first, int count, bool (*get)(int channel, struct radio_memory *out))
{
	memset(e, 0, sizeof(*e));
	if (count <= 0 || count > MEMEDIT_MAX || get == NULL)
		return false;
	for (int i = 0; i < count; i++) {
		if (!get(first + i, &e->orig[i]) || !e->orig[i].valid || e->orig[i].raw_len == 0)
			return false;	/* not read yet: READ ALL first */
		e->at[i] = i;
	}
	e->first = first;
	e->count = count;
	e->next = -1;
	e->active = true;
	return true;
}

void memedit_end(struct memedit *e)
{
	e->active = false;
	e->next = -1;
}

const struct radio_memory *memedit_shown(const struct memedit *e, int pos)
{
	if (!e->active || pos < 0 || pos >= e->count)
		return NULL;
	return e->at[pos] < 0 ? &C_EMPTY : &e->orig[e->at[pos]];
}

bool memedit_insert(struct memedit *e, int pos)
{
	if (!e->active || pos < 0 || pos >= e->count || !memedit_shown(e, e->count - 1)->empty)
		return false;	/* the last one would be pushed out */
	memmove(&e->at[pos + 1], &e->at[pos], (size_t)(e->count - 1 - pos) * sizeof(e->at[0]));
	e->at[pos] = -1;
	return true;
}

bool memedit_delete(struct memedit *e, int pos)
{
	if (!e->active || pos < 0 || pos >= e->count)
		return false;
	memmove(&e->at[pos], &e->at[pos + 1], (size_t)(e->count - 1 - pos) * sizeof(e->at[0]));
	e->at[e->count - 1] = -1;
	return true;
}

int memedit_move(struct memedit *e, int pos, int dir)
{
	const int to = pos + (dir < 0 ? -1 : 1);
	int t;

	if (!e->active || pos < 0 || pos >= e->count || to < 0 || to >= e->count)
		return pos;
	t = e->at[pos];
	e->at[pos] = e->at[to];
	e->at[to] = t;
	return to;
}

bool memedit_changed(const struct memedit *e, int pos)
{
	if (!e->active || pos < 0 || pos >= e->count || e->at[pos] == pos)
		return false;
	return !(memedit_shown(e, pos)->empty && e->orig[pos].empty);
}

int memedit_pending(const struct memedit *e)
{
	int n = 0;

	for (int i = 0; i < e->count; i++)
		if (memedit_changed(e, i))
			n++;
	return n;
}

void memedit_write_start(struct memedit *e)
{
	e->next = e->active ? 0 : -1;
}

int memedit_write_next(struct memedit *e, const uint8_t **raw, size_t *len)
{
	const struct radio_memory *m;
	int channel;

	if (!e->active || e->next < 0)
		return -1;
	while (e->next < e->count && !memedit_changed(e, e->next))
		e->next++;
	if (e->next >= e->count) {
		e->next = -1;
		return -1;
	}
	m = memedit_shown(e, e->next);
	channel = e->first + e->next;
	*raw = m->empty ? NULL : m->raw;
	*len = m->empty ? 0 : m->raw_len;
	e->next++;
	return channel;
}
