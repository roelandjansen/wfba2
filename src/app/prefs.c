// SPDX-License-Identifier: GPL-3.0-or-later
//
// wfba2's own settings file:
//
//	keyer1=CQ CQ DE ...		M1-M8, as typed
//	main=x,y			window positions; scope windows with ,open / ,closed
//	scope_main=x,y,open
//

#include "app/prefs.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "app/paths.h"

static const char *const C_WIN_KEYS[PREFS_WIN_COUNT] = { "main", "scope_main", "scope_sub" };

void prefs_init(struct prefs *p)
{
	static const char *const C_KEYER[PREFS_KEYER_N] = {
		"CQ CQ CQ DE", "599 TU", "TU 73", "QRZ?", "AGN?", "", "", ""
	};

	memset(p, 0, sizeof(*p));
	for (int i = 0; i < PREFS_KEYER_N; i++)
		snprintf(p->keyer[i], sizeof(p->keyer[i]), "%s", C_KEYER[i]);
}

int prefs_file(char *out, size_t size)
{
	char dir[PATHS_MAX];
	int n;

	if (paths_config_dir(dir, sizeof(dir)) != 0)
		return -1;
	n = snprintf(out, size, "%s/wfba2.conf", dir);
	return (n < 0 || (size_t)n >= size) ? -1 : 0;
}

//
// Loading: unknown keys and bad values are skipped
//

static void parse_win(struct prefs_win *w, const char *v)
{
	char state[16] = "";
	int x;
	int y;

	if (sscanf(v, "%d,%d,%15s", &x, &y, state) >= 2) {
		w->valid = true;
		w->x = x;
		w->y = y;
		w->open = strcmp(state, "open") == 0;
	}
}

int prefs_load(struct prefs *p, const char *path)
{
	char line[256];
	FILE *f = fopen(path, "r");

	if (f == NULL)
		return 0;	/* none yet: the defaults */
	while (fgets(line, sizeof(line), f) != NULL) {
		char *eq = strchr(line, '=');
		char *end;

		if (line[0] == '#' || eq == NULL)
			continue;
		*eq = '\0';
		end = eq + 1 + strcspn(eq + 1, "\r\n");
		*end = '\0';
		if (strncmp(line, "keyer", 5) == 0) {
			const int i = atoi(line + 5) - 1;

			if (i >= 0 && i < PREFS_KEYER_N)
				snprintf(p->keyer[i], sizeof(p->keyer[i]), "%.*s", PREFS_KEYER_LEN - 1, eq + 1);
			continue;
		}
		for (int w = 0; w < PREFS_WIN_COUNT; w++) {
			if (strcmp(line, C_WIN_KEYS[w]) == 0)
				parse_win(&p->win[w], eq + 1);
		}
	}
	fclose(f);
	return 0;
}

//
// Saving: a temporary file renamed over the old one
//

int prefs_save(const struct prefs *p, const char *path)
{
	char tmp[PATHS_MAX + 8];
	FILE *f;
	int fd;
	int ok;

	if (snprintf(tmp, sizeof(tmp), "%s.tmp", path) >= (int)sizeof(tmp))
		return -1;
	fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0600);
	if (fd < 0)
		return -1;
	f = fdopen(fd, "w");
	if (f == NULL) {
		close(fd);
		unlink(tmp);
		return -1;
	}

	fprintf(f, "# wfba2 settings\n");
	for (int i = 0; i < PREFS_KEYER_N; i++)
		fprintf(f, "keyer%d=%s\n", i + 1, p->keyer[i]);
	for (int w = 0; w < PREFS_WIN_COUNT; w++) {
		if (!p->win[w].valid)
			continue;
		if (w == PREFS_WIN_MAIN)
			fprintf(f, "%s=%d,%d\n", C_WIN_KEYS[w], p->win[w].x, p->win[w].y);
		else
			fprintf(f, "%s=%d,%d,%s\n", C_WIN_KEYS[w], p->win[w].x, p->win[w].y,
				p->win[w].open ? "open" : "closed");
	}

	ok = fflush(f) == 0 && fsync(fileno(f)) == 0;
	if (fclose(f) != 0)
		ok = 0;
	if (!ok || rename(tmp, path) != 0) {
		unlink(tmp);
		return -1;
	}
	return 0;
}
