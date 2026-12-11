// SPDX-License-Identifier: GPL-3.0-or-later
//
// The memory editor (2026-12-11): the rig's channels as read, rearranged here, then written
// back. Each channel is kept as the rig answered it (libx6100_app addition 68: its bytes),
// so a channel moved or pushed down by an insert is written to its new number unchanged,
// every field the rig holds with it (tone, duplex, DV call signs, name). Only the channels
// whose content changed are written; one left empty is cleared.
//

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "model/radio_state.h"

#define MEMEDIT_MAX	128

struct memedit {
	bool active;
	int first;			/* the channel number of position 0 */
	int count;
	struct radio_memory orig[MEMEDIT_MAX];	/* as read, by original position */
	int at[MEMEDIT_MAX];		/* the original position shown at each position, -1 empty */
	int next;			/* write back: the next position to look at, -1 not writing */
};

//
// Editing
//

// The channels as read now (get: the channel's last read); false, and not active, while
// one is not read yet
bool memedit_begin(struct memedit *e, int first, int count, bool (*get)(int channel, struct radio_memory *out));
void memedit_end(struct memedit *e);

// An empty channel in at pos, the ones from pos on one down: false when the last one is
// not empty (it would be pushed out)
bool memedit_insert(struct memedit *e, int pos);
// The channel at pos out, the ones after it one up, the last one empty
bool memedit_delete(struct memedit *e, int pos);
// The channel at pos one up (dir -1) or down (+1), swapped with its neighbour; its new
// position, or pos when it is at the end
int memedit_move(struct memedit *e, int pos, int dir);

// What is shown at pos; changed: not what the rig holds there
const struct radio_memory *memedit_shown(const struct memedit *e, int pos);
bool memedit_changed(const struct memedit *e, int pos);
int memedit_pending(const struct memedit *e);

//
// Write back: the next channel to write from the position next on, its bytes (raw NULL:
// clear it); -1 when done
//

void memedit_write_start(struct memedit *e);
int memedit_write_next(struct memedit *e, const uint8_t **raw, size_t *len);
