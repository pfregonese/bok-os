#pragma once

/* The last couple of kilobytes of what happened, each line stamped with the uptime. Also goes
 * out of the serial pins as it happens. Read it with `tools/bok.py log`. */
void log_line(const char *text);
/* Copies out from `offset`, oldest first. Returns bytes copied, 0 at the end. */
int log_read(int offset, char *out, int max);
