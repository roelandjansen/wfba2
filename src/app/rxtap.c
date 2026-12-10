// SPDX-License-Identifier: GPL-3.0-or-later
//
// The received audio for more than one reader, and the TX audio (libx6100_app addition
// 66). See rxtap.h.
//

#include "app/rxtap.h"

static float G_BUF[RXTAP_SOURCES][RXTAP_MAX];
static float G_SINK[2048];
static size_t G_N[RXTAP_SOURCES];
static uint32_t G_RATE;
static uint32_t G_TX_RATE;

// One source's samples this pass; more than a pass can hold dropped
static size_t take(struct session *s, int src, float *buf)
{
	size_t got = 0;
	size_t n;

	while (got < RXTAP_MAX && (n = src == RXTAP_TX ? session_tx_tap(s, buf + got, RXTAP_MAX - got) :
			session_rx_tap(s, src, buf + got, RXTAP_MAX - got)) > 0)
		got += n;
	while ((src == RXTAP_TX ? session_tx_tap(s, G_SINK, sizeof(G_SINK) / sizeof(G_SINK[0])) :
			session_rx_tap(s, src, G_SINK, sizeof(G_SINK) / sizeof(G_SINK[0]))) > 0)
		;
	return got;
}

void rxtap_pump(struct session *s)
{
	for (int src = 0; src < RXTAP_SOURCES; src++)
		G_N[src] = 0;
	G_RATE = s != NULL ? session_rx_tap_rate(s) : 0;
	G_TX_RATE = s != NULL ? session_tx_tap_rate(s) : 0;
	if (s == NULL)
		return;
	for (int src = 0; src < RXTAP_SOURCES; src++)
		G_N[src] = take(s, src, G_BUF[src]);
}

size_t rxtap_get(int src, const float **out)
{
	if (src < 0 || src >= RXTAP_SOURCES) {
		*out = NULL;
		return 0;
	}
	*out = G_BUF[src];
	return G_N[src];
}

uint32_t rxtap_rate(void)
{
	return G_RATE;
}

uint32_t rxtap_tx_rate(void)
{
	return G_TX_RATE;
}
