#pragma once
#include <stdbool.h>

typedef struct {
  int year; /* full year, e.g. 2027 */
  int month, day, hour, minute, second;
} DateTime;

/* The RTC keeps running across resets and firmware swaps while the battery is connected, so
 * the time set by the stock firmware is normally still there. False if it was never set. */
bool rtc_get(DateTime *out);
bool rtc_set(const DateTime *t);
