#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct {
  uint16_t hz; /* 0 = rest */
  uint16_t ms; /* 0 = end of tune */
} Note;

void notify_init(void);
/* Call every 1ms or so from the service task: times the motor and plays tunes. */
void notify_service(void);
/* Both return at once; they do nothing if the matching setting is off. */
void notify_haptic(uint32_t ms);
void notify_tune(const Note *tune);
void notify_configure(bool haptics, int volume /* 0-4 */);
void notify_silence(void);

extern const Note TUNE_BOOT[], TUNE_OK[], TUNE_BACK[], TUNE_SCORE[], TUNE_LOSE[], TUNE_FOUND[];
