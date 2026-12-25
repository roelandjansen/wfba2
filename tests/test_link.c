// SPDX-License-Identifier: GPL-3.0-or-later
//
// Saved connection to core profile, status line text, and a connect to a port
// nobody answers (the session must end cleanly, not hang).
//

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "app/conns.h"
#include "app/link.h"

static int G_FAILS;

#define CHECK(cond) do { \
	if (!(cond)) { \
		fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
		G_FAILS++; \
	} \
} while (0)

static void test_profile(void)
{
	struct conn c;
	struct profile p;

	conn_defaults(&c);
	snprintf(c.host, sizeof(c.host), "%s", "192.168.1.70");
	c.port = 50001;
	snprintf(c.host_alt, sizeof(c.host_alt), "%s", "rig.lan:50002");
	snprintf(c.user, sizeof(c.user), "%s", "user16charsxxxxx");
	snprintf(c.pass, sizeof(c.pass), "%s", "secret");
	snprintf(c.client, sizeof(c.client), "%s", "shack-pc");
	c.rx_codec = 0x10;
	c.rx_rate = 24000;
	c.latency = 90;
	c.tx_codec = 0x01;
	c.tx_rate = 8000;
	c.ptt_timeout = 0;
	c.mic_gain = 200;
	c.lan_mod = false;

	link_profile(&c, "/usr/share/wfba2/rigs", 0, 0, &p);
	CHECK(strcmp(p.host, "192.168.1.70") == 0);
	CHECK(p.port_control == 50001);
	CHECK(strcmp(p.host_alt, "rig.lan:50002") == 0);
	CHECK(strcmp(p.username, "user16charsxxxxx") == 0);
	CHECK(strcmp(p.password, "secret") == 0);
	CHECK(strcmp(p.client_name, "shack-pc") == 0);
	CHECK(p.rx_codec == 0x10 && p.rx_sample == 24000 && p.rx_latency == 90);
	CHECK(p.tx_codec == 0x01 && p.tx_sample == 8000 && p.tx_latency == 90);
	CHECK(strcmp(p.rig_dir, "/usr/share/wfba2/rigs") == 0);
	CHECK(p.mic_gain == 200);
	CHECK(!p.lan_mod);

	//
	// No audio devices: no pipelines. PTT is enabled with a heartbeat (the core
	// refuses it without a TX path); the time-out stays as set (0 = off)
	//
	CHECK(p.dev_rate == 0 && p.cap_rate == 0);
	CHECK(p.enable_ptt);
	CHECK(p.ptt_heartbeat_ms == 1000);
	CHECK(!p.ptt_timeout_enabled);

	//
	// Playback and capture rates as the devices opened; a PTT time-out of 120 s
	//
	c.ptt_timeout = 120;
	link_profile(&c, "rigs", 48000, 44100, &p);
	CHECK(p.dev_rate == 48000 && p.cap_rate == 44100);
	CHECK(p.ptt_timeout_enabled && p.ptt_timeout_s == 120);
	c.ptt_timeout = 0;

	//
	// An empty client name falls back to wfba2
	//
	c.client[0] = '\0';
	link_profile(&c, "rigs", 0, 0, &p);
	CHECK(strcmp(p.client_name, "wfba2") == 0);
}

static void test_describe(void)
{
	struct session_info info;
	char text[128];

	memset(&info, 0, sizeof(info));
	info.state = SESSION_CONNECTED;
	snprintf(info.radio_name, sizeof(info.radio_name), "%s", "IC-7610");
	link_describe(&info, "shack", text, sizeof(text));
	CHECK(strcmp(text, "Connected: shack - IC-7610") == 0);
	info.host_alt = true;
	link_describe(&info, "shack", text, sizeof(text));
	CHECK(strcmp(text, "Connected: shack - IC-7610 (internal address)") == 0);

	info.state = SESSION_FAILED;
	info.reason = SESSION_REASON_AUTH;
	link_describe(&info, "shack", text, sizeof(text));
	CHECK(strstr(text, "shack: ") == text);
	CHECK(strstr(text, session_reason_name(SESSION_REASON_AUTH)) != NULL);

	info.state = SESSION_CLOSED;
	link_describe(&info, "", text, sizeof(text));
	CHECK(strcmp(text, "Disconnected") == 0);
}

//
// Connect to a local port with no server: the session keeps trying (are-you-there)
// and must close cleanly within a short time when asked
//

static void test_connect_nobody(void)
{
	struct conn c;
	struct link_view v;
	struct timespec t0;
	struct timespec t1;
	double secs;

	conn_defaults(&c);
	snprintf(c.label, sizeof(c.label), "%s", "nobody");
	snprintf(c.host, sizeof(c.host), "%s", "127.0.0.1");
	c.port = 9;	/* discard: nothing answers on UDP */

	CHECK(link_open(&c, "rigs", false) == 0);
	CHECK(link_session() != NULL);
	link_poll(&v);
	CHECK(v.open);
	CHECK(!v.connected);

	clock_gettime(CLOCK_MONOTONIC, &t0);
	link_close();
	clock_gettime(CLOCK_MONOTONIC, &t1);
	secs = (double)(t1.tv_sec - t0.tv_sec) + (double)(t1.tv_nsec - t0.tv_nsec) / 1e9;
	CHECK(secs < 0.5);			/* the disconnect runs in the background */
	CHECK(link_session() == NULL);

	link_poll(&v);
	CHECK(!v.open);
	CHECK(v.closing);
	CHECK(strcmp(v.text, "Disconnecting...") == 0);

	link_wait();
	clock_gettime(CLOCK_MONOTONIC, &t1);
	secs = (double)(t1.tv_sec - t0.tv_sec) + (double)(t1.tv_nsec - t0.tv_nsec) / 1e9;
	CHECK(secs < 3.0);
	link_poll(&v);
	CHECK(!v.closing);
	CHECK(strcmp(v.text, "Disconnected") == 0);
}

int main(void)
{
	test_profile();
	test_describe();
	test_connect_nobody();

	if (G_FAILS != 0) {
		fprintf(stderr, "test_link: %d failed\n", G_FAILS);
		return EXIT_FAILURE;
	}
	printf("test_link: ok\n");
	return EXIT_SUCCESS;
}
