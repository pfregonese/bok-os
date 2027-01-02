/*
 * These remotes all send the same short message over and over while a button is held, with a
 * long silence in between. So: collect pulses until a silence, then see which layout fits.
 *
 *   PT2262/EV1527  24 bits of 4 units (1 = on 3, off 1; 0 = on 1, off 3), then on 1
 *   CAME, Nice FLO on 1, then 12 bits of 3 units (1 = off 2, on 1; 0 = off 1, on 2)
 *                  CAME's unit is about 320us and Nice's about 700us. CAME also has 24 bits.
 *   KeeLoq         66 bits of 3 units (1 = on 1, off 2; 0 = on 2, off 1), unit about 400us.
 *                  A rolling code: different on every press, so only recognized.
 *
 * The receiver also turns background noise into pulses, so a fixed code only counts once the
 * same message has arrived twice in a row.
 */
#include "subghz_decode.h"
#include <string.h>

#define MAX_PULSES 140
#define GAP_US 2400U    /* longer than any "off" inside a message */
#define GLITCH_US 80U   /* shorter than any real pulse: noise, smoothed over */
#define AGAIN_US 200000U /* repeats further apart than this don't confirm each other */

static uint16_t pulse[MAX_PULSES]; /* on, off, on, ... */
static int count;
static bool overflow;

static bool run_level; /* the stretch being put together, glitches included */
static uint32_t run_us;

static RemoteCode last;
static uint32_t since_last;
static bool have_last;
static uint16_t last_shape[MAX_PULSES];

void subghz_decode_reset(void) {
  count = 0;
  overflow = false;
  run_us = 0;
  run_level = false;
  have_last = false;
  since_last = 0;
}

static bool near(uint32_t us, uint32_t want) {
  uint32_t slack = want * 35U / 100U + 40U;
  return us + slack >= want && us <= want + slack;
}

static uint32_t total(int from, int to) {
  uint32_t t = 0;
  for (int i = from; i < to; i++) {
    t += pulse[i];
  }
  return t;
}

/* `n` bits of two pulses each from `from`. `one`: lengths in units of the first and second
 * pulse of a 1; a 0 has them swapped. */
static bool read_bits(int from, int n, uint32_t unit, int one_first, int one_second, uint32_t *code) {
  uint32_t v = 0;
  for (int i = 0; i < n; i++) {
    uint32_t a = pulse[from + i * 2], b = pulse[from + i * 2 + 1];
    uint32_t first = unit * (uint32_t)one_first, second = unit * (uint32_t)one_second;
    if (near(a, first) && near(b, second) && (a > b) == (first > second)) {
      v = v << 1 | 1U;
    } else if (near(a, second) && near(b, first) && (a > b) == (second > first)) {
      v <<= 1;
    } else {
      return false;
    }
  }
  *code = v;
  return true;
}

static bool recognize(RemoteCode *c) {
  uint32_t code = 0, unit;
  c->pulses = (uint8_t)count;
  if (count == 49) {
    unit = total(0, 48) / 96U;
    if (unit >= 120U && unit <= 650U && near(pulse[48], unit) && read_bits(0, 24, unit, 3, 1, &code)) {
      *c = (RemoteCode){RemotePt2262, code, 24, (uint16_t)unit, 49};
      return code != 0 && code != 0xFFFFFFU;
    }
  }
  if (count == 25 || count == 49) {
    int bits = count / 2;
    unit = total(1, count) / (uint32_t)(bits * 3);
    bool came = unit >= 230U && unit <= 430U, nice = unit >= 550U && unit <= 850U && bits == 12;
    if ((came || nice) && near(pulse[0], unit) && read_bits(1, bits, unit, 2, 1, &code)) {
      *c = (RemoteCode){came ? RemoteCame : RemoteNice, code, (uint8_t)bits, (uint16_t)unit, (uint8_t)count};
      return true;
    }
  }
  if (count >= 131 && count <= 135 && (count & 1)) { /* 66 bits; some makers add one or two */
    int bits = count / 2; /* the last bit's "off" is part of the silence */
    unit = total(0, bits * 2) / (uint32_t)(bits * 3);
    if (unit >= 280U && unit <= 560U && read_bits(0, 32, unit, 1, 2, &code) &&
        read_bits(64, bits - 32, unit, 1, 2, &code)) {
      *c = (RemoteCode){RemoteRolling, 0, 66, (uint16_t)unit, (uint8_t)count};
      return true;
    }
  }
  return false;
}

static bool same_shape(void) {
  if (!have_last || last.pulses != count) {
    return false;
  }
  for (int i = 0; i < count; i++) {
    if (!near(pulse[i], last_shape[i])) {
      return false;
    }
  }
  return true;
}

/* A silence ended the message. */
static bool finish(RemoteCode *out) {
  RemoteCode c = {.kind = RemoteUnknown};
  bool known = recognize(&c);
  if (!known) {
    c = (RemoteCode){.kind = RemoteUnknown, .pulses = (uint8_t)count};
    if (count < 17) {
      return false; /* too short to tell apart from noise */
    }
    uint32_t shortest = 0xFFFFU;
    for (int i = 0; i < count; i++) {
      shortest = pulse[i] < shortest ? pulse[i] : shortest;
    }
    c.unit_us = (uint16_t)shortest;
  }
  bool again = have_last && since_last < AGAIN_US && last.kind == c.kind &&
               (known ? last.code == c.code && last.bits == c.bits : same_shape());
  last = c;
  have_last = true;
  since_last = 0;
  memcpy(last_shape, pulse, sizeof pulse);
  if (again || c.kind == RemoteRolling) {
    *out = c;
    return true;
  }
  return false;
}

static bool take_run(bool level, uint32_t us, RemoteCode *out) {
  since_last = since_last > 0x7FFFFFFFU ? since_last : since_last + us;
  if (!level && us >= GAP_US) {
    bool found = count > 0 && !overflow && finish(out);
    count = 0;
    overflow = false;
    return found;
  }
  if (count == 0 && !level) {
    return false; /* messages start with the carrier on */
  }
  if (count >= MAX_PULSES) {
    overflow = true;
    return false;
  }
  pulse[count++] = (uint16_t)(us > 0xFFFFU ? 0xFFFFU : us);
  return false;
}

bool subghz_decode_feed(bool level, uint32_t us, RemoteCode *out) {
  if (run_us == 0) {
    run_level = level;
    run_us = us;
    return false;
  }
  if (level == run_level || us < GLITCH_US) {
    run_us += us;
    return false;
  }
  bool found = take_run(run_level, run_us, out);
  run_level = level;
  run_us = us;
  return found;
}

const char *subghz_remote_name(const RemoteCode *c) {
  switch (c->kind) {
  case RemotePt2262:
    return "PT2262 / EV1527";
  case RemoteCame:
    return "CAME";
  case RemoteNice:
    return "Nice FLO";
  case RemoteRolling:
    return "Rolling code";
  default:
    return "Unknown remote";
  }
}
