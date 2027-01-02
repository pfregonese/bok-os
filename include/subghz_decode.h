#pragma once
#include <stdbool.h>
#include <stdint.h>

/* Recognizes simple on/off-keyed remotes from a stream of pulse lengths. Pure logic, tested on
 * the computer by tools/test. Read-only by design: nothing here or in the radio driver can
 * send, and rolling codes are named but not kept. */

typedef enum { RemotePt2262, RemoteCame, RemoteNice, RemoteRolling, RemoteUnknown } RemoteKind;

typedef struct {
  RemoteKind kind;
  uint32_t code; /* 0 for RemoteRolling and RemoteUnknown */
  uint8_t bits;
  uint16_t unit_us; /* length of the shortest pulse */
  uint8_t pulses;
} RemoteCode;

void subghz_decode_reset(void);
/* One stretch of carrier on (level true) or off. True when `out` holds something new or
 * repeated: a held button reports again and again. */
bool subghz_decode_feed(bool level, uint32_t us, RemoteCode *out);
const char *subghz_remote_name(const RemoteCode *c);
