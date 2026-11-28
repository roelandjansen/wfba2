// SPDX-License-Identifier: GPL-3.0-or-later
//
// The one connection to a radio. Phase 1: no audio pipelines (dev_rate and
// cap_rate 0) and PTT disabled; the session still logs in, opens CI-V and
// reads the radio state.
//

#include "app/link.h"

#include <stdio.h>
#include <string.h>

#include "app/log.h"

struct link {
	struct session *s;
	char label[CONN_LABEL_MAX];
	enum session_state last_state;
	enum session_reason last_reason;
	char last_status[CONTROL_STATUS_LEN];
	char last_radio[33];
};

static struct link G_LINK;

//
// Mapping
//

void link_profile(const struct conn *c, const char *rig_dir, struct profile *out)
{
	memset(out, 0, sizeof(*out));
	snprintf(out->host, sizeof(out->host), "%s", c->host);
	out->port_control = c->port;
	snprintf(out->username, sizeof(out->username), "%s", c->user);
	snprintf(out->password, sizeof(out->password), "%s", c->pass);
	snprintf(out->client_name, sizeof(out->client_name), "%s", c->client[0] != '\0' ? c->client : "wfba2");

	out->rx_codec = c->rx_codec;
	out->rx_sample = c->rx_rate;
	out->rx_latency = c->latency;
	out->tx_codec = c->tx_codec;
	out->tx_sample = c->tx_rate;
	out->tx_latency = c->latency;

	snprintf(out->rig_dir, sizeof(out->rig_dir), "%s", rig_dir);
	out->poll_ms = 0;

	//
	// Phase 1: receive state only. TX settings are carried so phase 5 only
	// has to switch them on
	//
	out->dev_rate = 0;
	out->cap_rate = 0;
	out->enable_ptt = false;
	out->ptt_timeout_enabled = c->ptt_timeout != 0;
	out->ptt_timeout_s = c->ptt_timeout != 0 ? c->ptt_timeout : 300;
	out->ptt_heartbeat_ms = 0;
	out->mic_gain = c->mic_gain;
	out->lan_mod = c->lan_mod;
}

void link_describe(const struct session_info *info, const char *label, char *out, size_t size)
{
	const char *who = label[0] != '\0' ? label : "radio";

	switch (info->state) {
	case SESSION_IDLE:
	case SESSION_RESOLVING:
	case SESSION_CONNECTING:
		snprintf(out, size, "Connecting to %s: %s", who, info->status[0] != '\0' ? info->status : session_state_name(info->state));
		break;
	case SESSION_CONNECTED:
		snprintf(out, size, "Connected: %s%s%s", who, info->radio_name[0] != '\0' ? " - " : "", info->radio_name);
		break;
	case SESSION_RADIO_GONE:
		snprintf(out, size, "%s: radio not responding", who);
		break;
	case SESSION_LOST:
	case SESSION_FAILED:
		snprintf(out, size, "%s: %s (%s)", who, session_state_name(info->state), session_reason_name(info->reason));
		break;
	case SESSION_CLOSED:
	default:
		snprintf(out, size, "Disconnected");
		break;
	}
}

int link_rx_index(const struct radio_state *st, int main_sub)
{
	const bool sub_selected = st->rx_selected.valid && st->rx_selected.value == 1;

	if (st->receivers < 2)
		return 0;
	return sub_selected ? 1 - main_sub : main_sub;
}

//
// Lifecycle
//

int link_open(const struct conn *c, const char *rig_dir)
{
	const struct session_hooks hooks = { NULL, NULL, NULL, NULL, NULL, NULL };
	struct profile p;

	if (G_LINK.s != NULL)
		link_close();
	memset(&G_LINK, 0, sizeof(G_LINK));
	snprintf(G_LINK.label, sizeof(G_LINK.label), "%.*s", (int)sizeof(G_LINK.label) - 1,
		c->label[0] != '\0' ? c->label : c->host);
	G_LINK.last_state = SESSION_IDLE;

	link_profile(c, rig_dir, &p);
	log_msg("connect %s (%s:%u as %s, rig files %s)", G_LINK.label, p.host, (unsigned int)p.port_control,
		p.username, p.rig_dir);
	if (session_connect(&G_LINK.s, &p, &hooks) != 0) {
		G_LINK.s = NULL;
		log_msg("connect %s: could not start the session", G_LINK.label);
		return -1;
	}
	return 0;
}

void link_close(void)
{
	if (G_LINK.s == NULL)
		return;
	log_msg("disconnect %s", G_LINK.label);
	session_disconnect(G_LINK.s);	/* PTT off, disconnect sent, sockets closed */
	G_LINK.s = NULL;
	log_msg("disconnected");
}

struct session *link_session(void)
{
	return G_LINK.s;
}

bool link_poll(struct link_view *out)
{
	struct session_info info;
	bool changed;

	memset(out, 0, sizeof(*out));
	if (G_LINK.s == NULL) {
		out->state = SESSION_CLOSED;
		snprintf(out->text, sizeof(out->text), "%s", "Disconnected");
		changed = G_LINK.last_state != SESSION_CLOSED;
		G_LINK.last_state = SESSION_CLOSED;
		return changed;
	}

	session_get_info(G_LINK.s, &info);
	out->open = true;
	out->state = info.state;
	out->reason = info.reason;
	out->connected = info.state == SESSION_CONNECTED;
	link_describe(&info, G_LINK.label, out->text, sizeof(out->text));
	if (out->connected)
		session_get_state(G_LINK.s, &out->radio);

	changed = info.state != G_LINK.last_state || info.reason != G_LINK.last_reason ||
		strcmp(info.radio_name, G_LINK.last_radio) != 0;
	if (changed)
		log_msg("%s: %s%s%s", G_LINK.label, session_state_name(info.state),
			info.reason != SESSION_REASON_NONE ? " / " : "",
			info.reason != SESSION_REASON_NONE ? session_reason_name(info.reason) : "");
	if (strcmp(info.status, G_LINK.last_status) != 0 && info.status[0] != '\0')
		log_msg("%s: %s", G_LINK.label, info.status);

	G_LINK.last_state = info.state;
	G_LINK.last_reason = info.reason;
	snprintf(G_LINK.last_status, sizeof(G_LINK.last_status), "%s", info.status);
	snprintf(G_LINK.last_radio, sizeof(G_LINK.last_radio), "%s", info.radio_name);
	return changed;
}
