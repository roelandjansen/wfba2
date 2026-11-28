// SPDX-License-Identifier: GPL-3.0-or-later
//
// wfba2's own settings, apart from the connections: the CW keyer memories, the
// window positions and which scope windows were open. One key=value file,
// written atomically.
//

#pragma once

#include <stdbool.h>
#include <stddef.h>

#define PREFS_KEYER_N		8
#define PREFS_KEYER_LEN		71	/* 70 characters */

enum prefs_window {
	PREFS_WIN_MAIN,
	PREFS_WIN_SCOPE_MAIN,
	PREFS_WIN_SCOPE_SUB,
	PREFS_WIN_COUNT
};

struct prefs_win {
	bool valid;
	int x;
	int y;
	bool open;		/* scope windows: open at the end of the last run */
};

struct prefs {

	//
	// CW keyer memories M1-M8
	//
	char keyer[PREFS_KEYER_N][PREFS_KEYER_LEN];

	//
	// Windows
	//
	struct prefs_win win[PREFS_WIN_COUNT];
};

//
// Lifecycle
//

void prefs_init(struct prefs *p);			/* defaults: CQ / 599 / TU keyer texts */
int prefs_load(struct prefs *p, const char *path);	/* a missing file is no error */
int prefs_save(const struct prefs *p, const char *path);
int prefs_file(char *out, size_t size);			/* <config dir>/wfba2.conf */
