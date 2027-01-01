#pragma once
#include <stdbool.h>

typedef struct {
  bool valid; /* false if the gauge didn't answer: show "unknown", never a made-up number */
  int percent;
  int millivolts;
  int milliamps; /* positive while charging */
  int temp_c;
  int health;
} BatteryInfo;

/* Reads the BQ27220 fuel gauge. */
void battery_read(BatteryInfo *out);
