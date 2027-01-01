/* Sub-GHz (receive only) and NFC. */
#include "apps.h"
#include "cc1101.h"
#include "nfc.h"
#include "notify.h"
#include "str.h"
#include "systick.h"
#include <stddef.h>
#include <string.h>

/* ---- Sub-GHz: a live signal meter on one frequency, or a sweep across its band ---- */

static const struct {
  uint32_t khz, sweep_from, sweep_to;
} BANDS[] = {{315000, 313000, 317000}, {390000, 388000, 392000}, {433920, 432900, 434940},
             {868350, 867300, 869400}, {915000, 912000, 918000}};
#define BAND_COUNT 5
#define BINS 128
#define DBM_MIN (-110)
#define DBM_MAX (-40)
#define PLOT_Y 53
#define PLOT_H 30

static int band = 2;
static bool sweeping;
static signed char trace[BINS]; /* dBm */
static signed char peak[BINS];
static int pos;
static int best = -128;

static void plot_reset(void) {
  memset(trace, -128, sizeof trace);
  memset(peak, -128, sizeof peak);
  pos = 0;
  best = -128;
  cc1101_tune(BANDS[band].khz);
}

static uint32_t bin_khz(int bin) {
  return BANDS[band].sweep_from +
         (BANDS[band].sweep_to - BANDS[band].sweep_from) * (uint32_t)bin / BINS;
}

static int read_dbm(void) {
  int v = cc1101_read_rssi_dbm();
  return v < -127 ? -127 : v > 0 ? 0 : v;
}

static int bar_height(int dbm) {
  int h = (dbm - DBM_MIN) * PLOT_H / (DBM_MAX - DBM_MIN);
  return h < 0 ? 0 : h > PLOT_H ? PLOT_H : h;
}

static void add_mhz(char *s, uint32_t khz) {
  str_add_int(s, (int)(khz / 1000U));
  str_add(s, ".");
  uint32_t f = khz % 1000U / 10U;
  str_add_02(s, (int)f);
}

static void subghz_enter(void) {
  cc1101_init();
  cc1101_reset();
  plot_reset();
}

static void subghz_sample(void) {
  if (sweeping) {
    for (int i = 0; i < 8; i++) { /* a full sweep takes 16 frames, about half a second */
      cc1101_tune(bin_khz(pos));
      delay_us(1300);
      int v = read_dbm();
      trace[pos] = (signed char)v;
      if (v > peak[pos]) {
        peak[pos] = (signed char)v;
      }
      pos = (pos + 1) % BINS;
    }
  } else {
    int v = -128; /* strongest of several looks, so short bursts aren't missed */
    for (int i = 0; i < 12; i++) {
      int r = read_dbm();
      v = r > v ? r : v;
      delay_us(400);
    }
    trace[pos] = (signed char)v;
    pos = (pos + 1) % BINS;
    best = v > best ? v : best;
  }
}

static void subghz_draw(void) {
  subghz_sample();
  char s[32] = "";
  add_mhz(s, BANDS[band].khz);
  str_add(s, " MHz");
  ui_header(sweeping ? "Sweep" : "Signal", s);

  for (int x = 0; x < BINS; x++) {
    int v = trace[sweeping ? x : (pos + x) % BINS];
    if (v > -128) {
      int h = bar_height(v);
      canvas_fill(x, PLOT_Y - h, 1, h, Black);
    }
    if (sweeping && peak[x] > -128) {
      canvas_pixel(x, PLOT_Y - bar_height(peak[x]) - 1, Black);
    }
  }
  canvas_fill(0, PLOT_Y, CANVAS_W, 1, Black);

  s[0] = '\0';
  if (sweeping) {
    int top = 0;
    for (int i = 1; i < BINS; i++) {
      top = peak[i] > peak[top] ? i : top;
    }
    if (pos & 2) {
      canvas_fill(pos, PLOT_Y - 2, 1, 2, Black);
    }
    str_add(s, "Peak ");
    add_mhz(s, bin_khz(top));
  } else {
    str_add_int(s, trace[(pos + BINS - 1) % BINS]);
    str_add(s, " dBm");
    char m[16] = "max ";
    str_add_int(m, best);
    text_right(126, 13, m, Black);
  }
  text_bold(2, 13, s, Black);
  text_bold(2, 55, "<", Black);
  text_center(64, 55, sweeping ? "OK: signal" : "OK: sweep", Black);
  text_right(126, 55, ">", Black);
}

static void subghz_event(const InputEvent *e) {
  int d = ui_step(e, ButtonRight) ? 1 : ui_step(e, ButtonLeft) ? -1 : 0;
  if (d) {
    band = (band + d + BAND_COUNT) % BAND_COUNT;
    notify_haptic(10);
    plot_reset();
  } else if (ui_tap(e, ButtonOk)) {
    sweeping = !sweeping;
    notify_haptic(15);
    plot_reset();
  } else if (ui_tap(e, ButtonBack)) {
    notify_tune(TUNE_BACK);
    nav_pop();
  }
}

const Screen SUBGHZ_SCREEN = {subghz_enter, cc1101_sleep, subghz_draw, subghz_event, true};

/* ---- NFC: looks for an ISO14443A card a few times a second ---- */

static bool field_on, field_failed;
static uint32_t next_poll, seen_at;
static uint8_t atqa[8];
static uint8_t atqa_len;

static void nfc_enter(void) {
  nfc_init();
  nfc_reset();
  field_on = nfc_field_on_iso14443a();
  field_failed = !field_on;
  atqa_len = 0;
  seen_at = 0;
  next_poll = systick_millis();
}

static void nfc_leave(void) {
  nfc_reset(); /* field off */
}

static void nfc_draw(void) {
  uint32_t now = systick_millis();
  ui_header("NFC", NULL);
  if (field_failed) {
    text_center(64, 30, "NFC chip not ready", Black);
    return;
  }
  if ((int32_t)(now - next_poll) >= 0) {
    uint8_t buf[8] = {0}, len = 0;
    if (nfc_poll_for_tag(buf, &len) && len >= 2) {
      if (atqa_len == 0) {
        notify_haptic(60);
        notify_tune(TUNE_FOUND);
        ui_led(0, 120, 0, 600);
      }
      memcpy(atqa, buf, sizeof atqa);
      atqa_len = len;
      seen_at = now;
    } else if (now - seen_at > 2500U) {
      atqa_len = 0;
    }
    next_poll = systick_millis() + 250U;
  }
  if (atqa_len) {
    canvas_round_frame(8, 18, 112, 32, 2, Black);
    text_bold(16, 23, "Card found", Black);
    char s[24] = "ATQA ";
    str_add_hex2(s, atqa[1]);
    str_add(s, " ");
    str_add_hex2(s, atqa[0]);
    text_bold(16, 36, s, Black);
    return;
  }
  /* Ripples from the back of the device, and a card drifting towards it */
  int f = (int)(ui_frame() % 48U);
  for (int i = 0; i < 3; i++) {
    int r = (f / 2 + i * 8) % 24;
    canvas_clip(13, 52);
    canvas_circle(40, 33, r + 4, Black);
    canvas_circle(40, 33, r + 5, Black);
  }
  canvas_clip(0, CANVAS_H);
  canvas_round_fill(34, 27, 13, 13, 2, Black);
  int cx = 82 + wave(ui_frame() * 4U, 5);
  canvas_round_fill(cx - 1, 24, 30, 20, 2, White);
  canvas_round_frame(cx, 25, 28, 18, 2, Black);
  canvas_round_frame(cx + 1, 26, 26, 16, 1, Black);
  canvas_fill(cx + 4, 30, 6, 4, Black);
  canvas_fill(cx + 4, 38, 14, 1, Black);
  text_center(64, 55, "Hold card to back", Black);
}

static void nfc_event(const InputEvent *e) {
  if (ui_tap(e, ButtonBack)) {
    notify_tune(TUNE_BACK);
    nav_pop();
  }
}

const Screen NFC_SCREEN = {nfc_enter, nfc_leave, nfc_draw, nfc_event, true};
