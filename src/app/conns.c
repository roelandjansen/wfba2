// SPDX-License-Identifier: GPL-3.0-or-later
//
// Saved connections: values, list and file.
//
// File format (one key=value per line, '#' comments):
//
//	[current]
//	label=...
//	host=...
//	[connection]
//	label=...
//
// "[current]" is the values in use, each "[connection]" one saved entry, in order.
// A value runs to the end of the line, unchanged (passwords may hold spaces or '=').
// Unknown keys and bad numbers are ignored: the default stays.
//

#include "app/conns.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

//
// Values
//

void conn_defaults(struct conn *c)
{
	memset(c, 0, sizeof(*c));
	c->port = 50001;
	snprintf(c->client, sizeof(c->client), "%s", "wfba2");
	c->rx_codec = 0x04;
	c->rx_rate = 48000;
	c->latency = 150;
	c->tx_codec = 0x04;
	c->tx_rate = 48000;
	c->ptt_timeout = 300;
	c->mic_gain = 100;
	c->rx_gain = 100;
	c->lan_mod = true;
}

static bool rate_ok(uint32_t r)
{
	return r == 48000 || r == 24000 || r == 16000 || r == 8000;
}

void conn_clamp(struct conn *c)
{
	if (c->port == 0)
		c->port = 50001;
	if (!rate_ok(c->rx_rate))
		c->rx_rate = 48000;
	if (!rate_ok(c->tx_rate))
		c->tx_rate = 48000;
	if (c->latency < 20)
		c->latency = 20;
	if (c->latency > 2000)
		c->latency = 2000;
	if (c->ptt_timeout != 0 && c->ptt_timeout < 30)
		c->ptt_timeout = 30;
	if (c->ptt_timeout > 999)
		c->ptt_timeout = 999;
	if (c->ptt_timeout < 0)
		c->ptt_timeout = 0;
	if (c->mic_gain < 100)
		c->mic_gain = 100;
	if (c->rx_gain < 100)
		c->rx_gain = 100;
	if (c->rx_gain > 1600)
		c->rx_gain = 1600;
	if (c->mic_gain > 400)
		c->mic_gain = 400;
}

//
// List
//

void conns_init(struct conn_store *st)
{
	memset(st, 0, sizeof(*st));
	conn_defaults(&st->current);
}

int conns_find(const struct conn_store *st, const char *label)
{
	size_t i;

	if (label == NULL || label[0] == '\0')
		return -1;
	for (i = 0; i < st->count; i++) {
		if (strcmp(st->list[i].label, label) == 0)
			return (int)i;
	}
	return -1;
}

int conns_put(struct conn_store *st, const struct conn *c)
{
	struct conn e = *c;
	int at;

	if (e.label[0] == '\0')
		snprintf(e.label, sizeof(e.label), "%.*s", (int)sizeof(e.label) - 1, e.host);
	if (e.label[0] == '\0')
		return CONN_PUT_NO_NAME;

	at = conns_find(st, e.label);
	if (at < 0) {
		if (st->count >= CONNS_MAX)
			return CONN_PUT_FULL;
		at = (int)st->count++;
	}
	st->list[at] = e;
	return at;
}

int conns_remove(struct conn_store *st, size_t at)
{
	if (at >= st->count)
		return -1;
	memmove(&st->list[at], &st->list[at + 1], (st->count - at - 1) * sizeof(st->list[0]));
	st->count--;
	return 0;
}

//
// File: reading
//

static void set_text(char *dst, size_t size, const char *v)
{
	snprintf(dst, size, "%s", v);
}

static bool parse_long(const char *v, long lo, long hi, long *out)
{
	char *end;
	long n;

	errno = 0;
	n = strtol(v, &end, 0);
	if (errno != 0 || end == v || *end != '\0' || n < lo || n > hi)
		return false;
	*out = n;
	return true;
}

static void set_key(struct conn *c, const char *k, const char *v)
{
	long n;

	if (strcmp(k, "label") == 0)
		set_text(c->label, sizeof(c->label), v);
	else if (strcmp(k, "host") == 0)
		set_text(c->host, sizeof(c->host), v);
	else if (strcmp(k, "host_alt") == 0)
		set_text(c->host_alt, sizeof(c->host_alt), v);
	else if (strcmp(k, "user") == 0)
		set_text(c->user, sizeof(c->user), v);
	else if (strcmp(k, "pass") == 0)
		set_text(c->pass, sizeof(c->pass), v);
	else if (strcmp(k, "client") == 0)
		set_text(c->client, sizeof(c->client), v);
	else if (strcmp(k, "port") == 0 && parse_long(v, 1, 65535, &n))
		c->port = (uint16_t)n;
	else if (strcmp(k, "rx_codec") == 0 && parse_long(v, 0, 255, &n))
		c->rx_codec = (uint8_t)n;
	else if (strcmp(k, "rx_rate") == 0 && parse_long(v, 0, 192000, &n))
		c->rx_rate = (uint32_t)n;
	else if (strcmp(k, "latency") == 0 && parse_long(v, 0, 65535, &n))
		c->latency = (uint16_t)n;
	else if (strcmp(k, "tx_codec") == 0 && parse_long(v, 0, 255, &n))
		c->tx_codec = (uint8_t)n;
	else if (strcmp(k, "tx_rate") == 0 && parse_long(v, 0, 192000, &n))
		c->tx_rate = (uint32_t)n;
	else if (strcmp(k, "ptt_timeout") == 0 && parse_long(v, 0, 999, &n))
		c->ptt_timeout = (int)n;
	else if (strcmp(k, "rx_gain") == 0 && parse_long(v, 0, 10000, &n))
		c->rx_gain = (unsigned int)n;
	else if (strcmp(k, "mic_gain") == 0 && parse_long(v, 0, 1000, &n))
		c->mic_gain = (unsigned int)n;
	else if (strcmp(k, "lan_mod") == 0 && parse_long(v, 0, 1, &n))
		c->lan_mod = n != 0;
	else if (strcmp(k, "fdv_keep") == 0 && parse_long(v, 0, 1, &n))
		c->fdv.keep = n != 0;
	else if (strcmp(k, "fdv_v1") == 0 && parse_long(v, 0, 1, &n))
		c->fdv.v1 = n != 0;
	else if (strcmp(k, "fdv_sub") == 0 && parse_long(v, 0, 1, &n))
		c->fdv.sub = n != 0;
	else if (strcmp(k, "fdv_receive") == 0 && parse_long(v, 0, 1, &n))
		c->fdv.receive = n != 0;
	else if (strcmp(k, "fdv_tx") == 0 && parse_long(v, 0, 1, &n))
		c->fdv.tx = n != 0;
	else if (strcmp(k, "fdv_usbd") == 0 && parse_long(v, 0, 1, &n))
		c->fdv.usbd = n != 0;
	else if (strcmp(k, "c4fm_keep") == 0 && parse_long(v, 0, 1, &n))
		c->c4fm.keep = n != 0;
	else if (strcmp(k, "c4fm_sub") == 0 && parse_long(v, 0, 1, &n))
		c->c4fm.sub = n != 0;
	else if (strcmp(k, "c4fm_receive") == 0 && parse_long(v, 0, 1, &n))
		c->c4fm.receive = n != 0;
}

int conns_load(struct conn_store *st, const char *path)
{
	FILE *f;
	char line[512];
	struct conn *cur = NULL;

	conns_init(st);
	f = fopen(path, "r");
	if (f == NULL)
		return errno == ENOENT ? 0 : -1;

	while (fgets(line, sizeof(line), f) != NULL) {
		size_t len = strlen(line);
		char *eq;

		while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r'))
			line[--len] = '\0';
		if (len == 0 || line[0] == '#')
			continue;

		if (strcmp(line, "[current]") == 0) {
			cur = &st->current;
			continue;
		}
		if (strcmp(line, "[connection]") == 0) {
			if (st->count >= CONNS_MAX) {
				cur = NULL;	/* entries past the limit are dropped */
				continue;
			}
			cur = &st->list[st->count++];
			conn_defaults(cur);
			continue;
		}

		eq = strchr(line, '=');
		if (cur == NULL || eq == NULL)
			continue;
		*eq = '\0';
		set_key(cur, line, eq + 1);
	}
	fclose(f);

	//
	// Entries without a name cannot be picked or replaced: drop them
	//
	for (size_t i = 0; i < st->count;) {
		if (st->list[i].label[0] == '\0')
			conns_remove(st, i);
		else
			i++;
	}
	conn_clamp(&st->current);
	for (size_t i = 0; i < st->count; i++)
		conn_clamp(&st->list[i]);
	return 0;
}

//
// File: writing (to a temporary file, then rename: never a half-written file)
//

// Text values cannot hold a line break; one would start a new key
static void put_text(FILE *f, const char *key, const char *v)
{
	fprintf(f, "%s=", key);
	for (; *v != '\0'; v++)
		fputc((*v == '\n' || *v == '\r') ? ' ' : *v, f);
	fputc('\n', f);
}

static void put_conn(FILE *f, const char *section, const struct conn *c)
{
	fprintf(f, "[%s]\n", section);
	put_text(f, "label", c->label);
	put_text(f, "host", c->host);
	fprintf(f, "port=%u\n", (unsigned int)c->port);
	if (c->host_alt[0] != '\0')
		put_text(f, "host_alt", c->host_alt);
	put_text(f, "user", c->user);
	put_text(f, "pass", c->pass);
	put_text(f, "client", c->client);
	fprintf(f, "rx_codec=0x%02x\n", (unsigned int)c->rx_codec);
	fprintf(f, "rx_rate=%u\n", (unsigned int)c->rx_rate);
	fprintf(f, "latency=%u\n", (unsigned int)c->latency);
	fprintf(f, "tx_codec=0x%02x\n", (unsigned int)c->tx_codec);
	fprintf(f, "tx_rate=%u\n", (unsigned int)c->tx_rate);
	fprintf(f, "ptt_timeout=%d\n", c->ptt_timeout);
	fprintf(f, "mic_gain=%u\n", c->mic_gain);
	fprintf(f, "rx_gain=%u\n", c->rx_gain);
	fprintf(f, "lan_mod=%d\n", c->lan_mod ? 1 : 0);
	if (c->fdv.keep)
		fprintf(f, "fdv_keep=1\nfdv_v1=%d\nfdv_sub=%d\nfdv_receive=%d\nfdv_tx=%d\nfdv_usbd=%d\n", c->fdv.v1,
			c->fdv.sub, c->fdv.receive, c->fdv.tx, c->fdv.usbd);
	if (c->c4fm.keep)
		fprintf(f, "c4fm_keep=1\nc4fm_sub=%d\nc4fm_receive=%d\n", c->c4fm.sub, c->c4fm.receive);
}

int conns_save(const struct conn_store *st, const char *path)
{
	char tmp[600];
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

	fprintf(f, "# wfba2 connections (holds passwords: keep mode 0600)\n");
	put_conn(f, "current", &st->current);
	for (size_t i = 0; i < st->count; i++)
		put_conn(f, "connection", &st->list[i]);

	ok = fflush(f) == 0 && fsync(fileno(f)) == 0;
	if (fclose(f) != 0)
		ok = 0;
	if (!ok || rename(tmp, path) != 0) {
		unlink(tmp);
		return -1;
	}
	return 0;
}
