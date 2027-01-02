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

/* BQ25896 charger. */
typedef enum { UsbUnknown, UsbAbsent, UsbPresent } UsbPower;
UsbPower battery_usb_power(void);
/* Disconnects the battery: on battery power this turns the whole device off within
 * milliseconds. Returns only if the charger didn't answer, or if something else is still
 * supplying power. Holding Back or plugging in USB reconnects it. */
void battery_disconnect(void);
/* Raw charger and gauge registers as text. out: at least 256 bytes. */
void battery_describe(char *out);
