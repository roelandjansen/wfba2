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

static const char *const C_WIN_KEYS[PREFS_WIN_COUNT] = { "main", "scope_main", "scope_sub", "cwdec", "ascope", "dstar",
	"memory", "fdv" };

void prefs_scope_defaults(struct prefs_scope *s)
{
	s->waveform = PREFS_WAVE_FILL_LINE;
	s->color_fill = PREFS_COLOR_FILL;
	s->color_line = PREFS_COLOR_LINE;
	s->color_peak = PREFS_COLOR_PEAK;
	s->max_hold = PREFS_HOLD_10S;
	s->marker = PREFS_MARKER_CARRIER;
	s->wf_speed = PREFS_SPEED_FAST;
	s->wf_peak_grid = 10;
	s->wf_marker_autohide = true;
	s->avg[0] = 1;
	s->avg[1] = 1;
}

void prefs_init(struct prefs *p)
{
	static const char *const C_KEYER[PREFS_KEYER_N] = {
		"CQ CQ CQ DE", "599 TU", "TU 73", "QRZ?", "AGN?", "", "", ""
	};

	memset(p, 0, sizeof(*p));
	for (int i = 0; i < PREFS_KEYER_N; i++)
		snprintf(p->keyer[i], sizeof(p->keyer[i]), "%s", C_KEYER[i]);
	prefs_scope_defaults(&p->scope);
	p->af[0] = 255;
	p->af[1] = 255;
	p->band_exchange = true;
	p->ascope.span_hz = PREFS_ASCOPE_SPAN_DEF;
	p->ascope.avg = 2;
	p->ascope.ref_db = PREFS_ASCOPE_REF_DEF;
	p->ascope.range_db = PREFS_ASCOPE_RANGE_DEF;
	memopad_init(&p->memopad);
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
	int width = 0;
	int height = 0;

	// x,y[,open|closed[,width,height]]: the size since the windows scale (older files: none)
	if (sscanf(v, "%d,%d,%15[^,],%d,%d", &x, &y, state, &width, &height) >= 2) {
		w->valid = true;
		w->x = x;
		w->y = y;
		w->open = strcmp(state, "open") == 0;
		w->w = width > 0 && height > 0 ? width : 0;
		w->h = width > 0 && height > 0 ? height : 0;
	}
}

// A scope setting: false if the key is not one
static bool parse_scope(struct prefs_scope *s, const char *key, const char *v)
{
	const long n = strtol(v, NULL, 0);

	if (strcmp(key, "scope_waveform") == 0 && n >= PREFS_WAVE_FILL && n <= PREFS_WAVE_FILL_LINE)
		s->waveform = (enum prefs_waveform)n;
	else if (strcmp(key, "scope_color_fill") == 0 && n >= 0 && n <= 0xffffff)
		s->color_fill = (unsigned int)n;
	else if (strcmp(key, "scope_color_line") == 0 && n >= 0 && n <= 0xffffff)
		s->color_line = (unsigned int)n;
	else if (strcmp(key, "scope_color_peak") == 0 && n >= 0 && n <= 0xffffff)
		s->color_peak = (unsigned int)n;
	else if (strcmp(key, "scope_max_hold") == 0 && n >= PREFS_HOLD_OFF && n <= PREFS_HOLD_ON)
		s->max_hold = (enum prefs_max_hold)n;
	else if (strcmp(key, "scope_marker") == 0 && n >= PREFS_MARKER_FILTER && n <= PREFS_MARKER_CARRIER)
		s->marker = (enum prefs_marker)n;
	else if (strcmp(key, "scope_wf_speed") == 0 && n >= PREFS_SPEED_SLOW && n <= PREFS_SPEED_FAST)
		s->wf_speed = (enum prefs_speed)n;
	else if (strcmp(key, "scope_wf_peak") == 0 && n >= 1 && n <= 10)
		s->wf_peak_grid = (int)n;
	else if (strcmp(key, "scope_wf_marker_autohide") == 0 && (n == 0 || n == 1))
		s->wf_marker_autohide = n != 0;
	else if (strcmp(key, "scope_avg_main") == 0 && n >= 1 && n <= 4)
		s->avg[0] = (int)n;
	else if (strcmp(key, "scope_avg_sub") == 0 && n >= 1 && n <= 4)
		s->avg[1] = (int)n;
	else
		return false;
	return true;
}

// AF / MUTE per receiver and the meter type
static bool parse_misc(struct prefs *p, const char *key, const char *v)
{
	const long n = strtol(v, NULL, 0);

	if (strcmp(key, "af_main") == 0 && n >= 0 && n <= 255)
		p->af[0] = (int)n;
	else if (strcmp(key, "af_sub") == 0 && n >= 0 && n <= 255)
		p->af[1] = (int)n;
	else if (strcmp(key, "mute_main") == 0 && (n == 0 || n == 1))
		p->mute[0] = n == 1;
	else if (strcmp(key, "mute_sub") == 0 && (n == 0 || n == 1))
		p->mute[1] = n == 1;
	else if (strcmp(key, "ascope_rx") == 0 && n >= 0 && n <= 2)	/* 2: TX */
		p->ascope.rx = (int)n;
	else if (strcmp(key, "ascope_span") == 0 && n >= 1000 && n <= 24000)
		p->ascope.span_hz = (int)n;
	else if (strcmp(key, "ascope_avg") == 0 && n >= 1 && n <= 8)
		p->ascope.avg = (int)n;
	else if (strcmp(key, "ascope_ref") == 0 && n >= -60 && n <= 0)
		p->ascope.ref_db = (int)n;
	else if (strcmp(key, "ascope_range") == 0 && n >= 40 && n <= 120)
		p->ascope.range_db = (int)n;
	else if (strcmp(key, "band_exchange") == 0 && (n == 0 || n == 1))
		p->band_exchange = n == 1;
	else if (strcmp(key, "meter") == 0 && (strcmp(v, "bar") == 0 || strcmp(v, "arc") == 0))
		p->meter_arc = strcmp(v, "arc") == 0;
	else
		return false;
	return true;
}

int prefs_load(struct prefs *p, const char *path)
{
	char line[512];	/* dstar_acc: twelve repeaters of about 31 characters */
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
		if (strncmp(line, "memopad", 7) == 0) {
			const int i = atoi(line + 7) - 1;

			// memopad1 the newest; a pad that does not parse stays empty
			if (i >= 0 && i < MEMOPAD_N && !memopad_parse(eq + 1, &p->memopad.pad[i]))
				memset(&p->memopad.pad[i], 0, sizeof(p->memopad.pad[i]));
			continue;
		}
		if (strcmp(line, "fdv_keep") == 0) {
			p->fdv.keep = atoi(eq + 1) != 0;
			continue;
		}
		if (strcmp(line, "fdv_v1") == 0) {
			p->fdv.v1 = atoi(eq + 1) != 0;
			continue;
		}
		if (strcmp(line, "fdv_sub") == 0) {
			p->fdv.sub = atoi(eq + 1) != 0;
			continue;
		}
		if (strcmp(line, "fdv_receive") == 0) {
			p->fdv.receive = atoi(eq + 1) != 0;
			continue;
		}
		if (strcmp(line, "fdv_tx") == 0) {
			p->fdv.tx = atoi(eq + 1) != 0;
			continue;
		}
		if (strcmp(line, "fdvr_on") == 0) {
			p->fdvr_on = atoi(eq + 1) != 0;
			continue;
		}
		if (strcmp(line, "fdvr_host") == 0) {
			snprintf(p->fdvr_host, sizeof(p->fdvr_host), "%s", eq + 1);
			continue;
		}
		if (strcmp(line, "fdv_call") == 0) {
			snprintf(p->fdv_call, sizeof(p->fdv_call), "%s", eq + 1);
			continue;
		}
		if (strcmp(line, "my_locator") == 0) {
			snprintf(p->my_locator, sizeof(p->my_locator), "%s", eq + 1);
			continue;
		}
		if (strcmp(line, "dstar_acc") == 0) {
			dv_access_parse(&p->dstar_acc, eq + 1);
			continue;
		}
		if (strncmp(line, "dstar_", 6) == 0) {
			static const char *const C_KEYS[DV_LISTS] = { "dstar_rpt", "dstar_ref", "dstar_call" };

			for (int l = 0; l < DV_LISTS; l++)
				if (strcmp(line, C_KEYS[l]) == 0)
					dv_book_parse(&p->dstar, (enum dv_list)l, eq + 1);
			continue;
		}
		if (strcmp(line, "audio_out") == 0 || strcmp(line, "audio_in") == 0) {
			char *dst = line[6] == 'o' ? p->audio_out : p->audio_in;

			snprintf(dst, PREFS_AUDIO_LEN, "%.*s", PREFS_AUDIO_LEN - 1, eq + 1);
			continue;
		}
		if (parse_misc(p, line, eq + 1))
			continue;
		if (parse_scope(&p->scope, line, eq + 1))
			continue;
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
	unlink(tmp);	/* a left-over one would keep its own mode, or be a link elsewhere */
	fd = open(tmp, O_WRONLY | O_CREAT | O_EXCL, 0600);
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
	fprintf(f, "scope_waveform=%d\n", (int)p->scope.waveform);
	fprintf(f, "scope_color_fill=0x%06x\n", p->scope.color_fill);
	fprintf(f, "scope_color_line=0x%06x\n", p->scope.color_line);
	fprintf(f, "scope_color_peak=0x%06x\n", p->scope.color_peak);
	fprintf(f, "scope_max_hold=%d\n", (int)p->scope.max_hold);
	fprintf(f, "scope_marker=%d\n", (int)p->scope.marker);
	fprintf(f, "scope_wf_speed=%d\n", (int)p->scope.wf_speed);
	fprintf(f, "scope_wf_peak=%d\n", p->scope.wf_peak_grid);
	fprintf(f, "scope_wf_marker_autohide=%d\n", p->scope.wf_marker_autohide ? 1 : 0);
	fprintf(f, "scope_avg_main=%d\nscope_avg_sub=%d\n", p->scope.avg[0], p->scope.avg[1]);
	if (p->fdv.keep)
		fprintf(f, "fdv_keep=1\nfdv_v1=%d\nfdv_sub=%d\nfdv_receive=%d\nfdv_tx=%d\n", p->fdv.v1, p->fdv.sub,
			p->fdv.receive, p->fdv.tx);
	fprintf(f, "fdvr_on=%d\n", p->fdvr_on ? 1 : 0);
	if (p->fdvr_host[0] != '\0')
		fprintf(f, "fdvr_host=%s\n", p->fdvr_host);
	if (p->fdv_call[0] != '\0')
		fprintf(f, "fdv_call=%s\n", p->fdv_call);
	if (p->my_locator[0] != '\0')
		fprintf(f, "my_locator=%s\n", p->my_locator);
	{
		static const char *const C_KEYS[DV_LISTS] = { "dstar_rpt", "dstar_ref", "dstar_call" };
		char t[DV_BOOK_N * (DV_FIELD + 1) + 1];

		for (int l = 0; l < DV_LISTS; l++) {
			dv_book_format(&p->dstar, (enum dv_list)l, t, sizeof(t));
			if (t[0] != '\0')
				fprintf(f, "%s=%s\n", C_KEYS[l], t);
		}
		{
			char a[DV_ACCESS_N * 40];

			dv_access_format(&p->dstar_acc, a, sizeof(a));
			if (a[0] != '\0')
				fprintf(f, "dstar_acc=%s\n", a);
		}
	}
	fprintf(f, "audio_out=%s\n", p->audio_out);
	fprintf(f, "audio_in=%s\n", p->audio_in);
	fprintf(f, "af_main=%d\naf_sub=%d\n", p->af[0], p->af[1]);
	fprintf(f, "mute_main=%d\nmute_sub=%d\n", p->mute[0] ? 1 : 0, p->mute[1] ? 1 : 0);
	fprintf(f, "meter=%s\n", p->meter_arc ? "arc" : "bar");
	fprintf(f, "band_exchange=%d\n", p->band_exchange ? 1 : 0);
	fprintf(f, "ascope_rx=%d\nascope_span=%d\nascope_avg=%d\nascope_ref=%d\nascope_range=%d\n", p->ascope.rx,
		p->ascope.span_hz, p->ascope.avg, p->ascope.ref_db, p->ascope.range_db);
	for (int i = 0; i < MEMOPAD_N; i++) {
		char t[64];

		if (!p->memopad.pad[i].used)
			break;
		memopad_format(&p->memopad.pad[i], t, sizeof(t));
		fprintf(f, "memopad%d=%s\n", i + 1, t);
	}
	for (int w = 0; w < PREFS_WIN_COUNT; w++) {
		if (!p->win[w].valid)
			continue;
		fprintf(f, "%s=%d,%d,%s", C_WIN_KEYS[w], p->win[w].x, p->win[w].y,
			w == PREFS_WIN_MAIN || p->win[w].open ? "open" : "closed");
		if (p->win[w].w > 0 && p->win[w].h > 0)
			fprintf(f, ",%d,%d", p->win[w].w, p->win[w].h);
		fprintf(f, "\n");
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
