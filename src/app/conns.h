// SPDX-License-Identifier: GPL-3.0-or-later
//
// Saved connections, as the libx6100_app connect page: the values in use plus
// a list of up to CONNS_MAX named entries. Save replaces an entry with the same
// name or adds one; Delete removes one. Kept in a plain key=value file, mode
// 0600 (it holds passwords).
//

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "core/passcode.h"

#define CONNS_MAX		16
#define CONN_LABEL_MAX		64
#define CONN_HOST_MAX		256
#define CONN_CLIENT_MAX		8

// The FreeDV window's REMEMBER FOR THIS RIG, per connection (2026-12-26): with keep the next
// connect with it starts as it was left. All false: MAIN, V2, RECEIVE and TX RADE off
struct conn_fdv {
	bool keep;
	bool v1;
	bool sub;
	bool receive;
	bool tx;		/* TX RADE lit */
	bool usbd;		/* USB-D 1.2k (core addition 95) */
};

// The C4FM window's, the same way (2027-01-02). All false: MAIN, RECEIVE off
struct conn_c4fm {
	bool keep;
	bool sub;
	bool receive;
};

struct conn {

	//
	// Identity
	//
	char label[CONN_LABEL_MAX];

	//
	// Server
	//
	char host[CONN_HOST_MAX];
	uint16_t port;
	char host_alt[CONN_HOST_MAX];	/* a second address, "host" or "host:port", "" none (2026-12-25) */

	//
	// Credentials
	//
	char user[PASSCODE_MAX + 1];
	char pass[PASSCODE_MAX + 1];
	char client[CONN_CLIENT_MAX + 1];

	//
	// Audio request (RS-BA1 codec bytes)
	//
	uint8_t rx_codec;
	uint32_t rx_rate;
	uint16_t latency;
	uint8_t tx_codec;
	uint32_t tx_rate;

	//
	// TX
	//
	int ptt_timeout;	/* s, 0 = off, else 30-999 */
	unsigned int mic_gain;	/* %, 100-400 */
	unsigned int rx_gain;	/* %, 100-1600: RX audio after AF (2026-12-12: the LAN audio is low) */
	bool lan_mod;		/* the rig's DATA OFF and DATA1 MOD to LAN while connected */

	struct conn_fdv fdv;	/* FreeDV: set by its window, not by Connect Set */
	struct conn_c4fm c4fm;	/* C4FM: the same */
};

struct conn_store {
	struct conn current;
	size_t count;
	struct conn list[CONNS_MAX];
};

enum conn_put_result {
	CONN_PUT_NO_NAME = -2,
	CONN_PUT_FULL = -1
};

//
// Values
//

void conn_defaults(struct conn *c);
void conn_clamp(struct conn *c);

//
// List
//

void conns_init(struct conn_store *st);
int conns_find(const struct conn_store *st, const char *label);
int conns_put(struct conn_store *st, const struct conn *c);	/* index, or enum conn_put_result */
int conns_remove(struct conn_store *st, size_t at);

//
// File
//

int conns_load(struct conn_store *st, const char *path);	/* a missing file is an empty store */
int conns_save(const struct conn_store *st, const char *path);
