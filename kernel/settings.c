#include "settings.h"
#include "display.h"
#include "notify.h"
#include "storage.h"

#define MAGIC 0x314B4F42U /* "BOK1" */
#define PATH "BOKOS/SETTINGS.BIN"

const uint16_t SETTINGS_TIMEOUTS[SETTINGS_TIMEOUT_COUNT] = {15, 30, 60, 300, 0};

Settings settings = {.magic = MAGIC,
                     .brightness = 7,
                     .contrast = 32,
                     .timeout = 1,
                     .haptics = 1,
                     .volume = 2,
                     .led = 1};

void settings_load(void) {
  Settings s;
  if (storage_read(PATH, 0, &s, sizeof s) == (int)sizeof s && s.magic == MAGIC &&
      s.brightness <= 10 && s.contrast >= 20 && s.contrast <= 44 &&
      s.timeout < SETTINGS_TIMEOUT_COUNT && s.volume <= 4) {
    settings = s;
  }
}

void settings_save(void) {
  if (storage_mkdir("BOKOS")) {
    storage_write(PATH, &settings, sizeof settings);
  }
}

void settings_apply(void) {
  display_set_contrast(settings.contrast);
  notify_configure(settings.haptics, settings.volume);
}
