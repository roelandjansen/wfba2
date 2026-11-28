// SPDX-License-Identifier: GPL-3.0-or-later
//
// Log lines to stderr with a local time stamp; the last line is kept for the UI.
//

#pragma once

#include <stddef.h>

#define LOG_LINE_MAX	256

//
// Logging
//

void log_msg(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

//
// Last line (for the status bar)
//

void log_last(char *out, size_t size);
unsigned int log_count(void);
