#pragma once
/* Made-up remote control signals, for the tests, the simulator and the website. */
#include <stdint.h>

enum { FakePt2262, FakeCame, FakeNice, FakeKeeloq, FakeOdd, FAKE_KINDS };
#define FAKE_MAX 160

/* One message, as alternating on/off lengths starting with on and ending with the long off.
 * Returns how many. */
static inline int fake_remote(int kind, uint32_t code, uint16_t *us) {
  int n = 0;
  if (kind == FakePt2262) {
    for (int i = 23; i >= 0; i--) {
      int one = (int)(code >> i & 1U);
      us[n++] = one ? 1050 : 350;
      us[n++] = one ? 350 : 1050;
    }
    us[n++] = 350;
    us[n++] = 10850;
  } else if (kind == FakeCame || kind == FakeNice) {
    uint16_t t = kind == FakeCame ? 320 : 700;
    us[n++] = t;
    for (int i = 11; i >= 0; i--) {
      int one = (int)(code >> i & 1U);
      us[n++] = (uint16_t)(one ? t * 2 : t);
      us[n++] = (uint16_t)(one ? t : t * 2);
    }
    us[n++] = (uint16_t)(t * 36);
  } else if (kind == FakeKeeloq) {
    for (int i = 0; i < 11; i++) {
      us[n++] = 400;
      us[n++] = 400;
    }
    us[n++] = 400;
    us[n++] = 4000;
    for (int i = 0; i < 66; i++) {
      int one = (int)((code * 2654435761U ^ (uint32_t)i * 40503U) >> (i % 17) & 1U);
      us[n++] = one ? 400 : 800;
      us[n++] = i == 65 ? 15600 : one ? 800 : 400;
    }
  } else { /* some layout the decoder doesn't know */
    for (int i = 0; i < 20; i++) {
      us[n++] = (uint16_t)(300 + (code >> i & 1U) * 500);
      us[n++] = 900;
    }
    us[n++] = 300;
    us[n++] = 9000;
  }
  return n;
}
