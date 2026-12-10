// SPDX-License-Identifier: GPL-3.0-or-later
//
// The D-STAR book. See dstar.h.
//

#include "app/dstar.h"

#include <string.h>

bool dstar_add(struct dstar_book *b, enum dstar_list list, const char *entry)
{
	char f[DV_FIELD + 1];
	int at;

	dv_field(f, entry);
	if (f[0] == ' ' || list < 0 || list >= DSTAR_LISTS)
		return false;
	for (at = 0; at < b->n[list]; at++)
		if (strcmp(b->e[list][at], f) == 0)
			break;
	if (at == 0 && b->n[list] > 0)
		return false;		/* at the front already */
	if (at == b->n[list]) {
		if (b->n[list] < DSTAR_BOOK_N)
			b->n[list]++;
		at = b->n[list] - 1;	/* the oldest drops out when full */
	}
	memmove(b->e[list][1], b->e[list][0], (size_t)at * sizeof(b->e[list][0]));
	memcpy(b->e[list][0], f, sizeof(f));
	return true;
}

bool dstar_learn(struct dstar_book *b, const char *ur, const char *r1, const char *r2)
{
	char target[DV_FIELD + 1];
	char gw[DV_FIELD + 1];
	bool changed = false;

	if (dv_gateway_of(r1, gw))
		changed |= dstar_add(b, DSTAR_RPT, r1);
	switch (dv_route_of(ur, r2, target)) {
	case DV_REPEATER:
		changed |= dstar_add(b, DSTAR_RPT, target);
		break;
	case DV_LINK:
		changed |= dstar_add(b, DSTAR_REF, target);
		break;
	case DV_CALL:
		changed |= dstar_add(b, DSTAR_CALL, target);
		break;
	default:
		break;
	}
	return changed;
}

void dstar_format(const struct dstar_book *b, enum dstar_list list, char *out, size_t size)
{
	size_t n = 0;

	if (size == 0)
		return;
	out[0] = '\0';
	for (int i = 0; i < b->n[list] && n + DV_FIELD + 2 <= size; i++) {
		if (i > 0)
			out[n++] = ',';
		memcpy(out + n, b->e[list][i], DV_FIELD);
		n += DV_FIELD;
		out[n] = '\0';
	}
}

void dstar_parse(struct dstar_book *b, enum dstar_list list, const char *text)
{
	const char *p = text;

	b->n[list] = 0;
	while (p != NULL && *p != '\0' && b->n[list] < DSTAR_BOOK_N) {
		const char *comma = strchr(p, ',');
		const size_t len = comma != NULL ? (size_t)(comma - p) : strlen(p);
		char one[DV_FIELD + 1];

		if (len > 0 && len <= DV_FIELD) {
			memcpy(one, p, len);
			one[len] = '\0';
			dv_field(b->e[list][b->n[list]], one);
			if (b->e[list][b->n[list]][0] != ' ')
				b->n[list]++;
		}
		p = comma != NULL ? comma + 1 : NULL;
	}
}
