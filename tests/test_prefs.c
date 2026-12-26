// SPDX-License-Identifier: GPL-3.0-or-later
//
// wfba2's settings file: defaults, a round trip, bad lines skipped.
//

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "app/prefs.h"

static int G_FAILS;

#define CHECK(cond) do { \
	if (!(cond)) { \
		fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
		G_FAILS++; \
	} \
} while (0)

int main(void)
{
	char dir[] = "/tmp/wfba2-prefs-XXXXXX";
	char path[256];
	struct prefs p;
	struct prefs q;
	struct stat sb;
	FILE *f;

	if (mkdtemp(dir) == NULL)
		return EXIT_FAILURE;
	snprintf(path, sizeof(path), "%s/wfba2.conf", dir);

	//
	// Defaults; no file yet is no error
	//
	prefs_init(&p);
	CHECK(strcmp(p.keyer[0], "CQ CQ CQ DE") == 0);
	CHECK(p.keyer[7][0] == '\0');
	CHECK(p.af[0] == 255 && p.af[1] == 255 && !p.mute[0] && !p.meter_arc);
	CHECK(p.band_exchange);
	CHECK(!p.win[PREFS_WIN_MAIN].valid);
	CHECK(prefs_load(&p, path) == 0);

	//
	// Round trip, mode 0600
	//
	snprintf(p.keyer[2], sizeof(p.keyer[2]), "%s", "TU 73 = GL");
	snprintf(p.audio_out, sizeof(p.audio_out), "%s", "USB Audio CODEC Analog Stereo");
	p.af[1] = 40;
	p.mute[0] = true;
	p.meter_arc = true;
	p.band_exchange = false;
	p.win[PREFS_WIN_MAIN] = (struct prefs_win){ true, 40, 30, false, 0, 0 };
	p.win[PREFS_WIN_SCOPE_SUB] = (struct prefs_win){ true, 1150, 470, true, 1032, 664 };
	CHECK(prefs_save(&p, path) == 0);
	CHECK(stat(path, &sb) == 0 && (sb.st_mode & 0777) == 0600);
	prefs_init(&q);
	CHECK(prefs_load(&q, path) == 0);
	CHECK(strcmp(q.keyer[2], "TU 73 = GL") == 0);
	CHECK(strcmp(q.keyer[0], "CQ CQ CQ DE") == 0);
	CHECK(strcmp(q.audio_out, "USB Audio CODEC Analog Stereo") == 0);
	CHECK(q.audio_in[0] == '\0');
	CHECK(q.af[0] == 255 && q.af[1] == 40 && q.mute[0] && !q.mute[1] && q.meter_arc);
	CHECK(!q.band_exchange);
	CHECK(!q.fdv.keep);	/* per connection since 2026-12-26 (conns); read from an old file below */
	CHECK(q.win[PREFS_WIN_MAIN].valid && q.win[PREFS_WIN_MAIN].x == 40 && q.win[PREFS_WIN_MAIN].y == 30);
	CHECK(q.win[PREFS_WIN_SCOPE_SUB].valid && q.win[PREFS_WIN_SCOPE_SUB].open);
	CHECK(q.win[PREFS_WIN_SCOPE_SUB].x == 1150 && q.win[PREFS_WIN_SCOPE_SUB].y == 470);
	CHECK(q.win[PREFS_WIN_SCOPE_SUB].w == 1032 && q.win[PREFS_WIN_SCOPE_SUB].h == 664);
	CHECK(q.win[PREFS_WIN_MAIN].w == 0 && q.win[PREFS_WIN_MAIN].h == 0);
	CHECK(!q.win[PREFS_WIN_SCOPE_MAIN].valid);

	//
	// Bad and unknown lines are skipped, a keyer text past 70 characters cut
	//
	f = fopen(path, "w");
	if (f != NULL) {
		fprintf(f, "# comment\nnonsense\nscope_main=abc\nkeyer9=lost\nkeyer0=lost\nfuture=1\n");
		fprintf(f, "main=12,34\nscope_sub=5,6,open,0,99\n");	/* older entries, a size of 0 */
		fprintf(f, "keyer1=%s\n", "0123456789012345678901234567890123456789012345678901234567890123456789XYZ");
		fclose(f);
	}
	prefs_init(&q);
	CHECK(prefs_load(&q, path) == 0);
	CHECK(!q.win[PREFS_WIN_SCOPE_MAIN].valid);
	CHECK(q.win[PREFS_WIN_MAIN].valid && q.win[PREFS_WIN_MAIN].x == 12 && q.win[PREFS_WIN_MAIN].w == 0);
	CHECK(q.win[PREFS_WIN_SCOPE_SUB].open && q.win[PREFS_WIN_SCOPE_SUB].w == 0 && q.win[PREFS_WIN_SCOPE_SUB].h == 0);
	CHECK(strlen(q.keyer[0]) == 70);
	CHECK(strcmp(q.keyer[1], "599 TU") == 0);

	//
	// Scope settings: RS-BA1's defaults, a round trip, values out of range ignored
	//
	prefs_init(&p);
	CHECK(p.scope.waveform == PREFS_WAVE_FILL_LINE && p.scope.max_hold == PREFS_HOLD_10S);
	CHECK(p.scope.color_fill == 0xff4a7c && p.scope.color_line == 0xffff80 && p.scope.color_peak == 0x00807c);
	CHECK(p.scope.wf_speed == PREFS_SPEED_FAST && p.scope.wf_peak_grid == 10 && p.scope.wf_marker_autohide);
	CHECK(p.scope.avg[0] == 1 && p.scope.avg[1] == 1);
	p.scope.waveform = PREFS_WAVE_LINE;
	p.scope.color_fill = 0x123456;
	p.scope.max_hold = PREFS_HOLD_ON;
	p.scope.marker = PREFS_MARKER_FILTER;
	p.scope.wf_speed = PREFS_SPEED_SLOW;
	p.scope.wf_peak_grid = 4;
	p.scope.wf_marker_autohide = false;
	p.scope.avg[0] = 3;
	p.scope.avg[1] = 4;
	CHECK(prefs_save(&p, path) == 0);
	prefs_init(&q);
	CHECK(prefs_load(&q, path) == 0);
	CHECK(q.scope.waveform == PREFS_WAVE_LINE && q.scope.color_fill == 0x123456);
	CHECK(q.scope.color_line == 0xffff80 && q.scope.max_hold == PREFS_HOLD_ON);
	CHECK(q.scope.marker == PREFS_MARKER_FILTER && q.scope.wf_speed == PREFS_SPEED_SLOW);
	CHECK(q.scope.wf_peak_grid == 4 && !q.scope.wf_marker_autohide);
	CHECK(q.scope.avg[0] == 3 && q.scope.avg[1] == 4);
	f = fopen(path, "w");
	if (f != NULL) {
		fprintf(f, "fdv_keep=1\nfdv_v1=1\nfdv_tx=1\n");
		fprintf(f, "scope_waveform=7\nscope_wf_peak=11\nscope_color_line=0x1000000\nscope_max_hold=1\n");
		fclose(f);
	}
	prefs_init(&q);
	CHECK(prefs_load(&q, path) == 0);
	CHECK(q.fdv.keep && q.fdv.v1 && q.fdv.tx && !q.fdv.receive);
	CHECK(q.scope.waveform == PREFS_WAVE_FILL_LINE && q.scope.wf_peak_grid == 10);
	CHECK(q.scope.color_line == 0xffff80 && q.scope.max_hold == PREFS_HOLD_10S);

	unlink(path);
	rmdir(dir);
	if (G_FAILS != 0) {
		fprintf(stderr, "test_prefs: %d failed\n", G_FAILS);
		return EXIT_FAILURE;
	}
	printf("test_prefs: ok\n");
	return EXIT_SUCCESS;
}
