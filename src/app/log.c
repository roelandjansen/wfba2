// SPDX-License-Identifier: GPL-3.0-or-later
//
// Log lines to stderr with a local time stamp; the last line is kept for the UI.
// Called from the UI thread only.
//

#include "app/log.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static char G_LAST[LOG_LINE_MAX];
static unsigned int G_COUNT;

void log_msg(const char *fmt, ...)
{
	char stamp[16] = "";
	struct timespec now;
	struct tm local;
	va_list ap;

	va_start(ap, fmt);
	vsnprintf(G_LAST, sizeof(G_LAST), fmt, ap);
	va_end(ap);
	G_COUNT++;

	if (clock_gettime(CLOCK_REALTIME, &now) == 0 && localtime_r(&now.tv_sec, &local) != NULL)
		strftime(stamp, sizeof(stamp), "%H:%M:%S", &local);
	fprintf(stderr, "%s %s\n", stamp, G_LAST);
}

void log_last(char *out, size_t size)
{
	if (size == 0)
		return;
	snprintf(out, size, "%s", G_LAST);
}

unsigned int log_count(void)
{
	return G_COUNT;
}
