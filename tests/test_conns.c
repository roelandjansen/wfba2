// SPDX-License-Identifier: GPL-3.0-or-later
//
// Saved connections: defaults, Save / Delete rules, file round trip, odd input.
//

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "app/conns.h"

static int G_FAILS;

#define CHECK(cond) do { \
	if (!(cond)) { \
		fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
		G_FAILS++; \
	} \
} while (0)

//
// A temporary file path (removed by the caller)
//

static void temp_path(char *out, size_t size)
{
	char dir[] = "/tmp/wfba2-test-XXXXXX";

	if (mkdtemp(dir) == NULL) {
		perror("mkdtemp");
		exit(EXIT_FAILURE);
	}
	snprintf(out, size, "%s/connections.conf", dir);
}

static void remove_temp(const char *path)
{
	char dir[512];
	char *slash;

	unlink(path);
	snprintf(dir, sizeof(dir), "%s", path);
	slash = strrchr(dir, '/');
	if (slash != NULL) {
		*slash = '\0';
		rmdir(dir);
	}
}

static struct conn make_conn(const char *label, const char *host)
{
	struct conn c;

	conn_defaults(&c);
	snprintf(c.label, sizeof(c.label), "%s", label);
	snprintf(c.host, sizeof(c.host), "%s", host);
	return c;
}

static void test_defaults(void)
{
	struct conn c;

	conn_defaults(&c);
	CHECK(c.port == 50001);
	CHECK(strcmp(c.client, "wfba2") == 0);
	CHECK(c.rx_codec == 0x04 && c.rx_rate == 48000);
	CHECK(c.tx_codec == 0x04 && c.tx_rate == 48000);
	CHECK(c.latency == 150);
	CHECK(c.ptt_timeout == 300);
	CHECK(c.mic_gain == 100);
	CHECK(c.rx_gain == 100);
	CHECK(c.lan_mod);
}

static void test_clamp(void)
{
	struct conn c;

	conn_defaults(&c);
	c.rx_rate = 44100;
	c.ptt_timeout = 10;
	c.mic_gain = 900;
	c.rx_gain = 5000;
	c.latency = 5;
	conn_clamp(&c);
	CHECK(c.rx_rate == 48000);
	CHECK(c.ptt_timeout == 30);
	CHECK(c.mic_gain == 400);
	CHECK(c.rx_gain == 1600);
	CHECK(c.latency == 20);

	c.ptt_timeout = 0;	/* off stays off */
	conn_clamp(&c);
	CHECK(c.ptt_timeout == 0);
}

static void test_put_remove(void)
{
	struct conn_store st;
	struct conn c;
	size_t i;

	conns_init(&st);

	//
	// A name or else the host; neither is refused
	//
	c = make_conn("", "");
	CHECK(conns_put(&st, &c) == CONN_PUT_NO_NAME);
	c = make_conn("", "ic7610.lan");
	CHECK(conns_put(&st, &c) == 0);
	CHECK(strcmp(st.list[0].label, "ic7610.lan") == 0);

	//
	// The same name replaces, a new one adds
	//
	c = make_conn("shack", "10.0.0.1");
	CHECK(conns_put(&st, &c) == 1);
	c = make_conn("shack", "10.0.0.2");
	CHECK(conns_put(&st, &c) == 1);
	CHECK(st.count == 2);
	CHECK(strcmp(st.list[1].host, "10.0.0.2") == 0);
	CHECK(conns_find(&st, "shack") == 1);
	CHECK(conns_find(&st, "nope") == -1);
	CHECK(conns_find(&st, "") == -1);

	//
	// Full at CONNS_MAX
	//
	for (i = st.count; i < CONNS_MAX; i++) {
		char name[16];

		snprintf(name, sizeof(name), "rig%zu", i);
		c = make_conn(name, "h");
		CHECK(conns_put(&st, &c) == (int)i);
	}
	c = make_conn("one too many", "h");
	CHECK(conns_put(&st, &c) == CONN_PUT_FULL);
	c = make_conn("shack", "10.0.0.3");	/* replacing still works when full */
	CHECK(conns_put(&st, &c) == 1);

	//
	// Delete keeps the order of the rest
	//
	CHECK(conns_remove(&st, 0) == 0);
	CHECK(strcmp(st.list[0].label, "shack") == 0);
	CHECK(st.count == CONNS_MAX - 1);
	CHECK(conns_remove(&st, CONNS_MAX) == -1);
}

static void test_round_trip(void)
{
	char path[512];
	struct conn_store st;
	struct conn_store back;
	struct conn c;
	struct stat sb;

	temp_path(path, sizeof(path));
	conns_init(&st);

	c = make_conn("IC-7610", "192.168.1.70");
	snprintf(c.user, sizeof(c.user), "%s", "pa3met");
	snprintf(c.pass, sizeof(c.pass), "%s", "p= w#d  x");	/* '=', '#' and spaces kept */
	snprintf(c.host_alt, sizeof(c.host_alt), "%s", "10.1.2.3:50001");
	c.fdv = (struct conn_fdv){ .keep = true, .v1 = true, .receive = true, .usbd = true };
	c.c4fm = (struct conn_c4fm){ .keep = true, .sub = true, .receive = true };
	c.rx_codec = 0x41;
	c.rx_rate = 16000;
	c.latency = 80;
	c.tx_codec = 0x01;
	c.tx_rate = 8000;
	c.ptt_timeout = 0;
	c.mic_gain = 250;
	c.rx_gain = 800;
	c.lan_mod = false;
	CHECK(conns_put(&st, &c) == 0);
	c = make_conn("IC-705", "ic705.lan");
	CHECK(conns_put(&st, &c) == 1);
	st.current = st.list[0];

	CHECK(conns_save(&st, path) == 0);
	CHECK(stat(path, &sb) == 0 && (sb.st_mode & 0777) == 0600);

	CHECK(conns_load(&back, path) == 0);
	CHECK(back.count == 2);
	CHECK(memcmp(&back.current, &st.current, sizeof(st.current)) == 0);
	CHECK(memcmp(&back.list[0], &st.list[0], sizeof(st.list[0])) == 0);
	CHECK(memcmp(&back.list[1], &st.list[1], sizeof(st.list[1])) == 0);
	CHECK(strcmp(back.list[0].pass, "p= w#d  x") == 0);
	CHECK(strcmp(back.list[0].host_alt, "10.1.2.3:50001") == 0 && back.list[1].host_alt[0] == '\0');
	CHECK(back.list[0].fdv.keep && back.list[0].fdv.v1 && !back.list[0].fdv.sub);
	CHECK(back.list[0].fdv.receive && !back.list[0].fdv.tx && !back.list[1].fdv.keep);
	CHECK(back.list[0].fdv.usbd && !back.list[1].fdv.usbd);
	CHECK(back.list[0].c4fm.keep && back.list[0].c4fm.sub && back.list[0].c4fm.receive);
	CHECK(!back.list[1].c4fm.keep && !back.list[1].c4fm.receive);

	remove_temp(path);
}

static void test_odd_files(void)
{
	char path[512];
	struct conn_store st;
	FILE *f;

	//
	// No file: an empty store with defaults
	//
	CHECK(conns_load(&st, "/nonexistent/wfba2/connections.conf") == 0);
	CHECK(st.count == 0 && st.current.port == 50001);

	//
	// Junk, unknown keys, bad numbers, CRLF, a nameless entry, keys before any section
	//
	temp_path(path, sizeof(path));
	f = fopen(path, "w");
	CHECK(f != NULL);
	if (f == NULL)
		return;
	fprintf(f, "host=ignored\n");
	fprintf(f, "[current]\r\n");
	fprintf(f, "label=cur\r\n");
	fprintf(f, "port=99999\n");		/* out of range: default stays */
	fprintf(f, "rx_rate=44100\n");		/* clamped */
	fprintf(f, "colour=blue\n");
	fprintf(f, "no equals sign\n");
	fprintf(f, "[connection]\n");
	fprintf(f, "host=nameless\n");		/* dropped */
	fprintf(f, "[connection]\n");
	fprintf(f, "label=ok\n");
	fprintf(f, "latency=abc\n");
	fprintf(f, "mic_gain=50\n");		/* clamped */
	fprintf(f, "rx_gain=20\n");		/* clamped */
	fclose(f);

	CHECK(conns_load(&st, path) == 0);
	CHECK(strcmp(st.current.label, "cur") == 0);
	CHECK(st.current.host[0] == '\0');
	CHECK(st.current.port == 50001);
	CHECK(st.current.rx_rate == 48000);
	CHECK(st.count == 1);
	CHECK(strcmp(st.list[0].label, "ok") == 0);
	CHECK(st.list[0].latency == 150);
	CHECK(st.list[0].mic_gain == 100);
	CHECK(st.list[0].rx_gain == 100);

	//
	// A line break in a value does not start a new key
	//
	conns_init(&st);
	snprintf(st.current.label, sizeof(st.current.label), "%s", "a\nhost=evil");
	CHECK(conns_save(&st, path) == 0);
	CHECK(conns_load(&st, path) == 0);
	CHECK(strcmp(st.current.label, "a host=evil") == 0);
	CHECK(st.current.host[0] == '\0');

	remove_temp(path);
}

int main(void)
{
	test_defaults();
	test_clamp();
	test_put_remove();
	test_round_trip();
	test_odd_files();

	if (G_FAILS != 0) {
		fprintf(stderr, "test_conns: %d failed\n", G_FAILS);
		return EXIT_FAILURE;
	}
	printf("test_conns: ok\n");
	return EXIT_SUCCESS;
}
