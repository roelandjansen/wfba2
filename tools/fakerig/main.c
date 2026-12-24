// SPDX-License-Identifier: GPL-3.0-or-later
//
// fakerig: a fake Icom LAN radio on this computer, for testing wfba2.
//
//	fakerig [--rig FILE|MODEL] [--bind ADDR] [--port N] [--user U --pass P] [--trace] [--quiet]
//
// MODEL is a rig file name without .rig (IC-785x, IC-7760, ...), looked up in the
// libx6100_app rigs/ next to this program's source tree, or $WFBA2_RIG_DIR. The
// default is IC-785x on 127.0.0.1:50001 (CI-V 50002, audio 50003), any login.
//
// Console (stdin), as if turned on the radio:
//	freq main|sub HZ    mode main|sub REG (1 USB, 0 LSB, 3 CW, 2 AM, 5 FM)
//	select main|sub     tx on|off       dup +|-|off      dw on|off      status      quit
//	sql main|sub open|shut (the squelch status, 15 01 / 15 05)
//

#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

#include "fakerig.h"

static volatile sig_atomic_t G_STOP;

static void on_signal(int sig)
{
	(void)sig;
	G_STOP = 1;
}

//
// Rig file: a path, or a model looked up in the rig directory
//

static int rig_path(const char *arg, char *out, size_t size)
{
	static const char *const C_DIRS[] = {
		"%s/../../third_party/libx6100_app/rigs",	/* build/<variant>/fakerig */
		"%s/../share/wfba2/rigs",
	};
	const char *env = getenv("WFBA2_RIG_DIR");
	char exe[512];
	char *slash;
#ifndef __APPLE__
	ssize_t n;
#endif

	if (strchr(arg, '/') != NULL || strstr(arg, ".rig") != NULL)
		return snprintf(out, size, "%s", arg) < (int)size ? 0 : -1;

	if (env != NULL && env[0] != '\0') {
		snprintf(out, size, "%s/%s.rig", env, arg);
		return access(out, R_OK) == 0 ? 0 : -1;
	}
#ifdef __APPLE__
	/* macOS has no /proc; _NSGetExecutablePath gives the same path */
	{
		uint32_t len = (uint32_t)sizeof(exe);

		if (_NSGetExecutablePath(exe, &len) != 0)
			return -1;
	}
#else
	n = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
	if (n <= 0)
		return -1;
	exe[n] = '\0';
#endif
	slash = strrchr(exe, '/');
	if (slash == NULL)
		return -1;
	*slash = '\0';
	for (size_t i = 0; i < sizeof(C_DIRS) / sizeof(C_DIRS[0]); i++) {
		char dir[600];

		snprintf(dir, sizeof(dir), C_DIRS[i], exe);
		if (snprintf(out, size, "%s/%s.rig", dir, arg) < (int)size && access(out, R_OK) == 0)
			return 0;
	}
	return -1;
}

//
// Console
//

static int receiver_of(const char *s)
{
	if (strcmp(s, "main") == 0 || strcmp(s, "0") == 0)
		return 0;
	if (strcmp(s, "sub") == 0 || strcmp(s, "1") == 0)
		return 1;
	return -1;
}

static void print_status(struct fakerig *f)
{
	struct fakerig_stats st;

	fakerig_get_stats(f, &st);
	printf("%s: client %s, CI-V %s, audio %s (codec 0x%02x %u Hz)\n", fakerig_model(f),
		st.client ? "yes" : "no", st.civ_open ? "open" : "closed", st.audio_open ? "open" : "closed",
		st.rx_codec, (unsigned int)st.rx_rate);
	printf("  MAIN %llu Hz mode %d, SUB %llu Hz mode %d, selected %s, dual watch %s, %s\n",
		(unsigned long long)st.freq_hz[0], st.mode_reg[0], (unsigned long long)st.freq_hz[1], st.mode_reg[1],
		st.selected == 0 ? "MAIN" : "SUB", st.dual_watch ? "on" : "off", st.transmit ? "TX" : "RX");
	printf("  logins %u (refused %u), CI-V in %u (unknown %u), scope rows %u, audio out %u, TX audio in %u bytes\n",
		st.logins, st.logins_refused, st.civ_frames_in, st.civ_unknown, st.scope_rows_sent,
		st.audio_packets_sent, st.audio_bytes_in);
	printf("  scope %s, %s, REF MAIN %d SUB %d (0.1 dB), HOLD MAIN %s SUB %s, mode MAIN %d SUB %d\n",
		st.scope_on ? "on" : "off", st.scope_dual ? "dual" : (st.scope_rx == 0 ? "single MAIN" : "single SUB"),
		st.scope_ref[0], st.scope_ref[1], st.scope_hold[0] ? "on" : "off", st.scope_hold[1] ? "on" : "off",
		st.scope_mode[0], st.scope_mode[1]);
	fflush(stdout);
}

static void console_line(struct fakerig *f, char *line)
{
	char *cmd = strtok(line, " \t\r\n");
	char *a = strtok(NULL, " \t\r\n");
	char *b = strtok(NULL, " \t\r\n");

	if (cmd == NULL)
		return;
	if (strcmp(cmd, "freq") == 0 && a != NULL && b != NULL && receiver_of(a) >= 0) {
		fakerig_set_freq(f, receiver_of(a), strtoull(b, NULL, 10));
	} else if (strcmp(cmd, "mode") == 0 && a != NULL && b != NULL && receiver_of(a) >= 0) {
		fakerig_set_mode(f, receiver_of(a), (int)strtol(b, NULL, 10));
	} else if (strcmp(cmd, "select") == 0 && a != NULL && receiver_of(a) >= 0) {
		fakerig_select(f, receiver_of(a));
	} else if (strcmp(cmd, "tx") == 0 && a != NULL) {
		fakerig_set_transmit(f, strcmp(a, "on") == 0);
	} else if (strcmp(cmd, "dw") == 0 && a != NULL) {
		fakerig_set_dual_watch(f, strcmp(a, "on") == 0);
	} else if (strcmp(cmd, "dup") == 0 && a != NULL) {
		// Duplex as set on the rig: Split/Duplex 12 DUP+, 11 DUP-, 10 simplex
		const uint8_t v = strcmp(a, "+") == 0 ? 0x12 : strcmp(a, "-") == 0 ? 0x11 : 0x10;

		fakerig_set_value(f, "Split/Duplex", -1, &v, 1);
	} else if (strcmp(cmd, "wav") == 0 && a != NULL && b != NULL && receiver_of(a) >= 0) {
		// A WAV as the receiver's audio, once (2026-12-24, RADE modem audio): wav main|sub FILE
		if (fakerig_play_wav(f, receiver_of(a), b) != 0)
			printf("wav: %s is no 16-bit mono PCM WAV\n", b);
	} else if (strcmp(cmd, "scopetx") == 0 && a != NULL) {
		// Scope rows while transmitting (2026-12-24): scopetx zero (all zero, as an IC-7110), scopetx on
		fakerig_set_scope_tx_zero(f, strcmp(a, "zero") == 0);
	} else if (strcmp(cmd, "txrec") == 0 && a != NULL) {
		// The TX audio to a WAV (2026-12-24, RADE transmit checked): txrec FILE, txrec off
		if (fakerig_tx_record(f, strcmp(a, "off") == 0 ? NULL : a) != 0)
			printf("txrec: %s cannot be written\n", a);
	} else if (strcmp(cmd, "ovf") == 0 && a != NULL) {
		// The ADC overflowing (Overflow Status, 15 07, 2026-12-24): ovf on|off
		const uint8_t v = strcmp(a, "on") == 0 ? 1 : 0;

		fakerig_set_value(f, "Overflow Status", -1, &v, 1);
	} else if (strcmp(cmd, "gw") == 0 && a != NULL) {
		fakerig_set_gateway(f, strcmp(a, "term") == 0 ? 1 : strcmp(a, "ap") == 0 ? 2 : 0);
	} else if (strcmp(cmd, "heard") == 0 && a != NULL) {
		// A D-STAR station heard on the local repeater: heard CALL [idle], heard off
		char calls[40];

		if (strcmp(a, "off") == 0) {
			fakerig_set_dv_heard(f, "", "", false);
		} else {
			snprintf(calls, sizeof(calls), "%-8.8s9700CQCQCQ  PI1FAK GPI1FAK B", a);
			fakerig_set_dv_heard(f, calls, "fakerig heard you", b == NULL || strcmp(b, "idle") != 0);
		}
	} else if (strcmp(cmd, "rxio") == 0 && a != NULL && b != NULL && receiver_of(a) >= 0) {
		// ANT-RX I/O set on the rig (IC-785x 16 53): 0 OFF, 1 A, 2 B
		const uint8_t v = (uint8_t)strtol(b, NULL, 10);

		fakerig_set_value(f, "RX Antenna", receiver_of(a), &v, 1);
	} else if (strcmp(cmd, "sql") == 0 && a != NULL && b != NULL && receiver_of(a) >= 0) {
		// The squelch open or shut on the rig (15 01 and 15 05; libx6100_app addition 82)
		const uint8_t v = strcmp(b, "open") == 0 ? 1 : 0;

		fakerig_set_value(f, "S Meter Sql Status", receiver_of(a), &v, 1);
		fakerig_set_value(f, "Various Squelch", receiver_of(a), &v, 1);
	} else if (strcmp(cmd, "gap") == 0 && a != NULL) {
		fakerig_set_scope_gap(f, (int)strtol(a, NULL, 10));
	} else if (strcmp(cmd, "values") == 0) {
		fakerig_print_values(f, stdout);
	} else if (strcmp(cmd, "status") == 0) {
		print_status(f);
	} else if (strcmp(cmd, "quit") == 0) {
		G_STOP = 1;
	} else {
		printf("commands: freq main|sub HZ, mode main|sub REG, select main|sub, tx on|off, dup +|-|off, dw on|off, gw term|ap|off, heard CALL [idle]|off, ovf on|off, wav main|sub FILE, txrec FILE|off, scopetx zero|on, rxio main|sub 0-2, sql main|sub open|shut, gap PERCENT, status, values, quit\n");
		fflush(stdout);
	}
}

static void usage(const char *prog)
{
	fprintf(stderr, "usage: %s [--rig FILE|MODEL] [--bind ADDR] [--port N] [--user U --pass P] [--trace] [--quiet]\n", prog);
}

int main(int argc, char *argv[])
{
	struct fakerig_opts o;
	struct fakerig *f;
	struct sigaction sa;
	const char *rig = "IC-785x";
	char path[700];
	char err[256];
	bool stdin_open = true;

	memset(&o, 0, sizeof(o));
	o.bind_addr = "127.0.0.1";
	o.port = 50001;
	o.verbose = true;

	for (int i = 1; i < argc; i++) {
		const bool more = i + 1 < argc;

		if (strcmp(argv[i], "--rig") == 0 && more) {
			rig = argv[++i];
		} else if (strcmp(argv[i], "--bind") == 0 && more) {
			o.bind_addr = argv[++i];
		} else if (strcmp(argv[i], "--port") == 0 && more) {
			o.port = (uint16_t)strtoul(argv[++i], NULL, 10);
		} else if (strcmp(argv[i], "--user") == 0 && more) {
			o.user = argv[++i];
		} else if (strcmp(argv[i], "--pass") == 0 && more) {
			o.pass = argv[++i];
		} else if (strcmp(argv[i], "--trace") == 0) {
			o.trace = true;
		} else if (strcmp(argv[i], "--quiet") == 0) {
			o.verbose = false;
		} else {
			usage(argv[0]);
			return EXIT_FAILURE;
		}
	}

	if (rig_path(rig, path, sizeof(path)) != 0) {
		fprintf(stderr, "error: no rig file for %s (set WFBA2_RIG_DIR or give a path)\n", rig);
		return EXIT_FAILURE;
	}
	o.rig_path = path;
	if (fakerig_open(&f, &o, err, sizeof(err)) != 0) {
		fprintf(stderr, "error: %s\n", err);
		return EXIT_FAILURE;
	}

	memset(&sa, 0, sizeof(sa));
	sa.sa_handler = on_signal;
	sigaction(SIGINT, &sa, NULL);
	sigaction(SIGTERM, &sa, NULL);

	printf("fakerig: %s on %s:%u (CI-V %u, audio %u), %s; type 'status' or 'quit'\n", fakerig_model(f),
		o.bind_addr, (unsigned int)fakerig_port(f, 0), (unsigned int)fakerig_port(f, 1),
		(unsigned int)fakerig_port(f, 2), o.user != NULL ? "login checked" : "any login");
	fflush(stdout);

	while (!G_STOP) {
		struct pollfd in = { STDIN_FILENO, POLLIN, 0 };

		fakerig_step(f, 5);
		if (stdin_open && poll(&in, 1, 0) > 0) {
			char line[256];

			if (fgets(line, sizeof(line), stdin) == NULL)
				stdin_open = false;	/* run on without a console (background) */
			else
				console_line(f, line);
		}
	}
	fakerig_close(f);
	return EXIT_SUCCESS;
}
