// SPDX-License-Identifier: GPL-3.0-or-later
//
// The received audio for more than one reader. See rxtap.h.
//

#include "app/rxtap.h"

static float G_BUF[2][RXTAP_MAX];
static float G_SINK[2048];
static size_t G_N[2];
static uint32_t G_RATE;

void rxtap_pump(struct session *s)
{
	G_N[0] = 0;
	G_N[1] = 0;
	G_RATE = s != NULL ? session_rx_tap_rate(s) : 0;
	if (s == NULL)
		return;
	for (int rx = 0; rx < 2; rx++) {
		size_t n;

		while (G_N[rx] < RXTAP_MAX &&
				(n = session_rx_tap(s, rx, G_BUF[rx] + G_N[rx], RXTAP_MAX - G_N[rx])) > 0)
			G_N[rx] += n;
		// More than a pass can hold (the loop held up): the rest dropped
		while (session_rx_tap(s, rx, G_SINK, sizeof(G_SINK) / sizeof(G_SINK[0])) > 0)
			;
	}
}

size_t rxtap_get(int rx, const float **out)
{
	if (rx < 0 || rx > 1) {
		*out = NULL;
		return 0;
	}
	*out = G_BUF[rx];
	return G_N[rx];
}

uint32_t rxtap_rate(void)
{
	return G_RATE;
}
