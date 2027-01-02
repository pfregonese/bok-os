#pragma once
#include <stdint.h>

/* Saved to BOKOS/SETTINGS.BIN on the SD card; defaults are used without one. */
typedef struct {
  uint32_t magic;
  uint8_t brightness; /* 0-10 */
  uint8_t contrast;   /* 20-44, the panel's SET_EV value */
  uint8_t timeout;    /* index into SETTINGS_TIMEOUTS */
  uint8_t haptics;
  uint8_t volume; /* 0-4 */
  uint8_t led;
  uint8_t calm; /* 1 = no splash, slides or moving icons; was reserved, so old files read 0 */
  uint8_t lock; /* LockMode; was reserved, so old files read 0 = off */
  uint16_t best_run;
  uint16_t best_snake;
  /* Added later: an older, shorter file leaves these at their defaults. Only ever append. */
  uint16_t meals; /* corn eaten, ever: sets the hen's level */
  uint8_t pin_len;
  uint8_t reserved;
  uint32_t pin_hash;
} Settings;

typedef enum { LockOff, LockSimple, LockPin, LOCK_MODES } LockMode;

#define PIN_MIN 4
#define PIN_MAX 8

#define SETTINGS_TIMEOUT_COUNT 5
extern const uint16_t SETTINGS_TIMEOUTS[SETTINGS_TIMEOUT_COUNT]; /* seconds, 0 = never */
extern Settings settings;

void settings_load(void);
void settings_save(void);
/* Pushes the current values out to the hardware. */
void settings_apply(void);
