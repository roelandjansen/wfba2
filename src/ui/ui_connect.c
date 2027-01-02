// SPDX-License-Identifier: GPL-3.0-or-later
//
// Connect Set dialog: the libx6100_app connect page on the desktop.
//
// The form shows the values in use; the list stands on their saved entry if there
// is one. Picking an entry fills the form; "(new connection)" only clears the name.
// Save keeps the form under its name (the same name replaces, a new one adds; no
// name: the server), Delete removes the picked entry, Connect stores the form as
// the values in use and connects.
//

#include "ui/ui_connect.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app/log.h"
#include "ui/ui_theme.h"
#include "ui/ui_widgets.h"

#define C_DLG_W		700
#define C_DLG_H		470

//
// Choices as the libx6100_app connect page (wfview's codec menu, RS-BA1 codec bytes)
//

static const char C_RX_CODEC_NAMES[] =
	"Opus 2ch\nOpus 1ch\nPCM16 2ch\nPCM16 1ch\nADPCM 1ch\nuLaw 2ch\nuLaw 1ch\nPCM8 2ch\nPCM8 1ch";
static const uint8_t C_RX_CODECS[] = { 0x41, 0x40, 0x10, 0x04, 0x80, 0x20, 0x01, 0x08, 0x02 };
static const char C_TX_CODEC_NAMES[] = "Opus\nPCM16\nADPCM\nuLaw\nPCM8";
static const uint8_t C_TX_CODECS[] = { 0x40, 0x04, 0x80, 0x01, 0x02 };
static const char C_RATE_NAMES[] = "48000\n24000\n16000\n8000";
static const uint32_t C_RATES[] = { 48000, 24000, 16000, 8000 };
static const char C_LANMOD_NAMES[] = "LAN while connected\nLeave as it is";
static const char C_NEW_ENTRY[] = "(new connection)";

struct dlg {
	struct conn_store *st;
	const char *path;
	const struct ui_connect_events *ev;
	int shown;			/* list position the form was filled from */

	//
	// Widgets
	//
	lv_obj_t *backdrop;
	lv_obj_t *list;
	lv_obj_t *label;
	lv_obj_t *host;
	lv_obj_t *host_alt;
	lv_obj_t *port;
	lv_obj_t *user;
	lv_obj_t *pass;
	lv_obj_t *client;
	lv_obj_t *rx_codec;
	lv_obj_t *rx_rate;
	lv_obj_t *latency;
	lv_obj_t *tx_codec;
	lv_obj_t *tx_rate;
	lv_obj_t *ptt_timeout;
	lv_obj_t *mic_gain;
	lv_obj_t *rx_gain;
	lv_obj_t *lan_mod;
	lv_obj_t *message;
};

static struct dlg G_DLG;

//
// Choice index helpers
//

static int index_of_u8(const uint8_t *v, size_t n, uint8_t want, int fallback)
{
	for (size_t i = 0; i < n; i++) {
		if (v[i] == want)
			return (int)i;
	}
	return fallback;
}

int ui_connect_rx_codec_index(uint8_t codec)
{
	return index_of_u8(C_RX_CODECS, sizeof(C_RX_CODECS), codec, 3);
}

int ui_connect_tx_codec_index(uint8_t codec)
{
	return index_of_u8(C_TX_CODECS, sizeof(C_TX_CODECS), codec, 1);
}

int ui_connect_rate_index(uint32_t rate)
{
	for (size_t i = 0; i < sizeof(C_RATES) / sizeof(C_RATES[0]); i++) {
		if (C_RATES[i] == rate)
			return (int)i;
	}
	return 0;
}

//
// Widgets
//

static void caption(lv_obj_t *p, int32_t x, int32_t y, const char *text)
{
	ui_text(p, x, y, text, UI_F_TEXT, 0xd0d0d0);
}

static lv_obj_t *field(lv_obj_t *p, int32_t x, int32_t y, int32_t w, const char *title, bool digits, uint32_t max_len)
{
	lv_obj_t *t;

	caption(p, x, y, title);
	t = lv_textarea_create(p);
	lv_obj_set_pos(t, x, y + 16);
	lv_obj_set_size(t, w, 32);
	lv_textarea_set_one_line(t, true);
	lv_obj_set_style_text_font(t, UI_F_BUTTON, 0);
	lv_obj_set_style_pad_ver(t, 6, 0);
	if (digits)
		lv_textarea_set_accepted_chars(t, "0123456789");
	if (max_len > 0)
		lv_textarea_set_max_length(t, max_len);
	return t;
}

static lv_obj_t *choice(lv_obj_t *p, int32_t x, int32_t y, int32_t w, const char *title, const char *options)
{
	lv_obj_t *d;

	caption(p, x, y, title);
	d = lv_dropdown_create(p);
	lv_obj_set_pos(d, x, y + 16);
	lv_obj_set_size(d, w, 32);
	lv_dropdown_set_options(d, options);
	lv_obj_set_style_text_font(d, UI_F_BUTTON, 0);
	lv_obj_set_style_pad_ver(d, 6, 0);
	return d;
}

static void say(const char *text)
{
	lv_label_set_text(G_DLG.message, text);
}

//
// Form <-> connection
//

static void set_number(lv_obj_t *t, long v)
{
	char text[16];

	snprintf(text, sizeof(text), "%ld", v);
	lv_textarea_set_text(t, text);
}

static long get_number(lv_obj_t *t, long fallback)
{
	const char *s = lv_textarea_get_text(t);
	char *end;
	long v;

	if (s == NULL || s[0] == '\0')
		return fallback;
	v = strtol(s, &end, 10);
	return *end == '\0' ? v : fallback;
}

static void fill(const struct conn *c)
{
	lv_textarea_set_text(G_DLG.label, c->label);
	lv_textarea_set_text(G_DLG.host, c->host);
	set_number(G_DLG.port, c->port);
	lv_textarea_set_text(G_DLG.host_alt, c->host_alt);
	lv_textarea_set_text(G_DLG.user, c->user);
	lv_textarea_set_text(G_DLG.pass, c->pass);
	lv_textarea_set_text(G_DLG.client, c->client);
	lv_dropdown_set_selected(G_DLG.rx_codec, (uint32_t)ui_connect_rx_codec_index(c->rx_codec));
	lv_dropdown_set_selected(G_DLG.rx_rate, (uint32_t)ui_connect_rate_index(c->rx_rate));
	set_number(G_DLG.latency, c->latency);
	lv_dropdown_set_selected(G_DLG.tx_codec, (uint32_t)ui_connect_tx_codec_index(c->tx_codec));
	lv_dropdown_set_selected(G_DLG.tx_rate, (uint32_t)ui_connect_rate_index(c->tx_rate));
	set_number(G_DLG.ptt_timeout, c->ptt_timeout);
	set_number(G_DLG.mic_gain, (long)c->mic_gain);
	set_number(G_DLG.rx_gain, (long)c->rx_gain);
	lv_dropdown_set_selected(G_DLG.lan_mod, c->lan_mod ? 0 : 1);
}

static void copy_text(char *dst, size_t size, lv_obj_t *t, bool trim)
{
	const char *s = lv_textarea_get_text(t);
	size_t len;

	if (s == NULL)
		s = "";
	if (trim) {
		while (*s == ' ')
			s++;
	}
	snprintf(dst, size, "%s", s);
	if (trim) {
		len = strlen(dst);
		while (len > 0 && dst[len - 1] == ' ')
			dst[--len] = '\0';
	}
}

static void read_form(struct conn *c)
{
	const uint32_t rxc = lv_dropdown_get_selected(G_DLG.rx_codec);
	const uint32_t rxr = lv_dropdown_get_selected(G_DLG.rx_rate);
	const uint32_t txc = lv_dropdown_get_selected(G_DLG.tx_codec);
	const uint32_t txr = lv_dropdown_get_selected(G_DLG.tx_rate);
	const long port = get_number(G_DLG.port, 50001);

	conn_defaults(c);
	copy_text(c->label, sizeof(c->label), G_DLG.label, true);
	copy_text(c->host, sizeof(c->host), G_DLG.host, true);
	copy_text(c->host_alt, sizeof(c->host_alt), G_DLG.host_alt, true);
	c->port = (uint16_t)(port > 0 && port <= 65535 ? port : 50001);
	copy_text(c->user, sizeof(c->user), G_DLG.user, false);
	copy_text(c->pass, sizeof(c->pass), G_DLG.pass, false);
	copy_text(c->client, sizeof(c->client), G_DLG.client, true);
	c->rx_codec = C_RX_CODECS[rxc < sizeof(C_RX_CODECS) ? rxc : 3];
	c->rx_rate = C_RATES[rxr < 4 ? rxr : 0];
	c->latency = (uint16_t)get_number(G_DLG.latency, 150);
	c->tx_codec = C_TX_CODECS[txc < sizeof(C_TX_CODECS) ? txc : 1];
	c->tx_rate = C_RATES[txr < 4 ? txr : 0];
	c->ptt_timeout = (int)get_number(G_DLG.ptt_timeout, 300);
	c->mic_gain = (unsigned int)get_number(G_DLG.mic_gain, 100);
	c->rx_gain = (unsigned int)get_number(G_DLG.rx_gain, 100);
	c->lan_mod = lv_dropdown_get_selected(G_DLG.lan_mod) == 0;
	// FreeDV's and C4FM's settings are their windows': those of the entry with this name stay (2026-12-26)
	{
		const int at = conns_find(G_DLG.st, c->label[0] != '\0' ? c->label : c->host);

		if (at >= 0) {
			c->fdv = G_DLG.st->list[at].fdv;
			c->c4fm = G_DLG.st->list[at].c4fm;
		}
	}
	conn_clamp(c);
}

//
// The list: the saved connections, then "(new connection)"; sel: position to show
//

static void show_list(int sel)
{
	char *opts;
	size_t size = sizeof(C_NEW_ENTRY);
	size_t n = 0;

	for (size_t i = 0; i < G_DLG.st->count; i++)
		size += strlen(G_DLG.st->list[i].label) + 1;
	opts = malloc(size);
	if (opts == NULL)
		return;
	for (size_t i = 0; i < G_DLG.st->count; i++)
		n += (size_t)snprintf(opts + n, size - n, "%s\n", G_DLG.st->list[i].label);
	snprintf(opts + n, size - n, "%s", C_NEW_ENTRY);
	lv_dropdown_set_options(G_DLG.list, opts);
	free(opts);

	G_DLG.shown = sel;
	lv_dropdown_set_selected(G_DLG.list, (uint32_t)sel);
}

static void store(void)
{
	if (G_DLG.path != NULL && conns_save(G_DLG.st, G_DLG.path) != 0) {
		say("Could not write the connections file");
		log_msg("could not write %s", G_DLG.path);
	}
}

//
// Events
//

static void on_list(lv_event_t *e)
{
	const int pos = (int)lv_dropdown_get_selected(lv_event_get_target(e));

	(void)e;
	if (pos == G_DLG.shown)
		return;
	G_DLG.shown = pos;
	if (pos < (int)G_DLG.st->count) {
		fill(&G_DLG.st->list[pos]);
		G_DLG.st->current = G_DLG.st->list[pos];	/* the one Connect uses: the status bar follows */
		store();
	} else
		lv_textarea_set_text(G_DLG.label, "");	/* new: the form stays as a start */
}

static void on_save(lv_event_t *e)
{
	struct conn c;
	char text[CONN_LABEL_MAX + 16];
	int at;

	(void)e;
	read_form(&c);
	at = conns_put(G_DLG.st, &c);
	if (at == CONN_PUT_NO_NAME) {
		say("Give the connection a name or a server");
		return;
	}
	if (at == CONN_PUT_FULL) {
		say("List full (16): delete one first");
		return;
	}
	G_DLG.st->current = G_DLG.st->list[at];
	store();
	lv_textarea_set_text(G_DLG.label, G_DLG.st->list[at].label);
	show_list(at);
	snprintf(text, sizeof(text), "Saved: %s", G_DLG.st->list[at].label);
	say(text);
}

static void on_delete(lv_event_t *e)
{
	const int at = (int)lv_dropdown_get_selected(G_DLG.list);
	char text[CONN_LABEL_MAX + 16];

	(void)e;
	if (at < 0 || at >= (int)G_DLG.st->count) {
		say("Pick a saved connection to delete");
		return;
	}
	snprintf(text, sizeof(text), "Deleted: %s", G_DLG.st->list[at].label);
	conns_remove(G_DLG.st, (size_t)at);
	store();
	show_list((int)G_DLG.st->count);	/* the form stays: Save brings it back */
	lv_textarea_set_text(G_DLG.label, "");
	say(text);
}

static void on_connect(lv_event_t *e)
{
	struct conn c;
	const struct ui_connect_events *ev = G_DLG.ev;

	(void)e;
	read_form(&c);
	if (c.host[0] == '\0') {
		say("Enter a server first");
		return;
	}
	G_DLG.st->current = c;
	store();
	ui_connect_close();
	if (ev != NULL && ev->connect != NULL)
		ev->connect(&c);
}

static void on_close(lv_event_t *e)
{
	(void)e;
	ui_connect_close();
}

static void on_show_pass(lv_event_t *e)
{
	(void)e;
	lv_textarea_set_password_mode(G_DLG.pass, !lv_textarea_get_password_mode(G_DLG.pass));
}

//
// Dialog
//

static lv_obj_t *dlg_button(lv_obj_t *p, int32_t x, int32_t y, int32_t w, const char *text, lv_event_cb_t cb)
{
	lv_obj_t *b = ui_button(p, x, y, w, 30, text, false);

	ui_button_on_click(b, cb, NULL);
	return b;
}

void ui_connect_open(lv_obj_t *scr, struct conn_store *st, const char *path, const struct ui_connect_events *ev)
{
	lv_obj_t *dlg;
	lv_obj_t *title;
	int at;

	if (G_DLG.backdrop != NULL)
		return;
	memset(&G_DLG, 0, sizeof(G_DLG));
	G_DLG.st = st;
	G_DLG.path = path;
	G_DLG.ev = ev;

	//
	// Modal: a dimmed backdrop over the whole window catches the clicks
	//
	G_DLG.backdrop = ui_box(scr, 0, 0, lv_obj_get_width(scr), lv_obj_get_height(scr), 0x000000);
	lv_obj_set_style_bg_opa(G_DLG.backdrop, LV_OPA_50, 0);
	lv_obj_add_flag(G_DLG.backdrop, LV_OBJ_FLAG_CLICKABLE);

	dlg = ui_panel(G_DLG.backdrop, 0, 0, C_DLG_W, C_DLG_H, NULL);
	lv_obj_center(dlg);
	lv_obj_set_style_bg_color(dlg, lv_color_hex(0x2c2c2c), 0);

	title = ui_box(dlg, 0, 0, C_DLG_W, 28, 0x1f4f8f);
	ui_text(title, 10, 6, "Connect Set", UI_F_BUTTON, 0xffffff);
	dlg_button(title, C_DLG_W - 34, 3, 28, LV_SYMBOL_CLOSE, on_close);
	lv_obj_set_height(lv_obj_get_child(title, -1), 22);

	//
	// Left column: list, name, actions, server and credentials
	//
	G_DLG.list = choice(dlg, 16, 38, 320, "Saved connections (up to 16)", C_NEW_ENTRY);
	lv_obj_add_event_cb(G_DLG.list, on_list, LV_EVENT_VALUE_CHANGED, NULL);
	G_DLG.label = field(dlg, 16, 90, 320, "Name of this connection", false, CONN_LABEL_MAX - 1);
	dlg_button(dlg, 16, 144, 100, "Connect", on_connect);
	dlg_button(dlg, 126, 144, 100, "Save", on_save);
	dlg_button(dlg, 236, 144, 100, "Delete", on_delete);
	G_DLG.host = field(dlg, 16, 184, 320, "Server (host name or IPv4 address)", false, CONN_HOST_MAX - 1);
	G_DLG.port = field(dlg, 16, 236, 120, "Control port", true, 5);
	G_DLG.host_alt = field(dlg, 148, 236, 188, "Internal address (optional)", false, CONN_HOST_MAX - 1);
	lv_textarea_set_placeholder_text(G_DLG.host_alt, "host or host:port");
	G_DLG.user = field(dlg, 16, 288, 320, "Username", false, PASSCODE_MAX);
	G_DLG.pass = field(dlg, 16, 340, 270, "Password", false, PASSCODE_MAX);
	lv_textarea_set_password_mode(G_DLG.pass, true);
	dlg_button(dlg, 292, 356, 44, LV_SYMBOL_EYE_OPEN, on_show_pass);
	G_DLG.client = field(dlg, 16, 392, 160, "Client name (max 8)", false, CONN_CLIENT_MAX);

	//
	// Right column: audio and TX
	//
	G_DLG.rx_codec = choice(dlg, 364, 38, 150, "RX codec", C_RX_CODEC_NAMES);
	G_DLG.rx_rate = choice(dlg, 528, 38, 150, "RX sample rate", C_RATE_NAMES);
	G_DLG.latency = field(dlg, 364, 90, 150, "Audio latency (ms)", true, 4);
	G_DLG.tx_codec = choice(dlg, 364, 142, 150, "TX codec", C_TX_CODEC_NAMES);
	G_DLG.tx_rate = choice(dlg, 528, 142, 150, "TX sample rate", C_RATE_NAMES);
	G_DLG.ptt_timeout = field(dlg, 364, 194, 314, "PTT timeout (s, 0 = off, 30-999)", true, 3);
	G_DLG.mic_gain = field(dlg, 364, 246, 150, "Mic gain (%, 100-400)", true, 3);
	G_DLG.rx_gain = field(dlg, 528, 246, 150, "RX gain (%, 100-1600)", true, 4);
	G_DLG.lan_mod = choice(dlg, 364, 298, 314, "Rig mic input (DATA OFF / DATA1 MOD)", C_LANMOD_NAMES);

	G_DLG.message = ui_text(dlg, 364, 360, "", UI_F_BUTTON, 0xffd060);
	lv_obj_set_width(G_DLG.message, 314);
	lv_label_set_long_mode(G_DLG.message, LV_LABEL_LONG_WRAP);
	dlg_button(dlg, C_DLG_W - 116, C_DLG_H - 46, 100, "Close", on_close);

	//
	// The form from the saved entry of the values in use, if there is one
	//
	at = conns_find(st, st->current.label);
	fill(at >= 0 ? &st->list[at] : &st->current);
	show_list(at >= 0 ? at : (int)st->count);
}

void ui_connect_close(void)
{
	const struct ui_connect_events *ev = G_DLG.ev;

	if (G_DLG.backdrop == NULL)
		return;
	// Closed from one of its own buttons: delete once the event has finished
	lv_obj_delete_async(G_DLG.backdrop);
	memset(&G_DLG, 0, sizeof(G_DLG));
	if (ev != NULL && ev->closed != NULL)
		ev->closed();
}

bool ui_connect_is_open(void)
{
	return G_DLG.backdrop != NULL;
}
