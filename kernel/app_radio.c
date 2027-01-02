/* Sub-GHz, receive only. */
#include "apps.h"
#include "cc1101.h"
#include "log.h"
#include "notify.h"
#include "str.h"
#include "subghz_decode.h"
#include "systick.h"
#include <stddef.h>
#include <string.h>

/* ---- Sub-GHz: a live signal meter on one frequency, a sweep across its band, or listening for
 * remotes. OK goes round the three. ---- */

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
typedef enum { Meter, Sweep, Remotes, VIEWS } View;
static View view;
static signed char trace[BINS]; /* dBm */
static signed char peak[BINS];
static int pos;
static int best = -128;

static void remotes_start(void);

static void plot_reset(void) {
  memset(trace, -128, sizeof trace);
  memset(peak, -128, sizeof peak);
  pos = 0;
  best = -128;
  if (view == Remotes) {
    remotes_start();
  } else {
    cc1101_tune(BANDS[band].khz);
  }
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

static void subghz_leave(void) {
  cc1101_listen_stop();
  cc1101_sleep();
}

/* ---- remotes ---- */

static RemoteCode heard;
static int presses; /* how many separate presses of the same button */
static uint32_t heard_at;
static int heard_dbm;
static int recent_dbm; /* strongest lately: a reading may land in the silence between repeats */

static void remotes_start(void) {
  subghz_decode_reset();
  recent_dbm = -127;
  cc1101_listen(BANDS[band].khz);
}

static void remotes_poll(void) {
  int dbm = read_dbm();
  recent_dbm = dbm > recent_dbm - 3 ? dbm : recent_dbm - 3;
  bool level;
  uint32_t us;
  RemoteCode c;
  while (cc1101_next_pulse(&level, &us)) {
    if (!subghz_decode_feed(level, us, &c)) {
      continue;
    }
    uint32_t now = systick_millis();
    bool same = presses > 0 && c.kind == heard.kind && c.code == heard.code && c.pulses == heard.pulses;
    bool still_held = same && now - heard_at < 600U;
    if (!same && c.kind == RemoteUnknown && presses > 0 && heard.kind != RemoteUnknown &&
        now - heard_at < 1500U) {
      continue; /* a garbled repeat of the remote we already recognized */
    }
    if (!still_held) {
      presses = same ? presses + 1 : 1;
      notify_haptic(40);
      notify_tune(TUNE_FOUND);
      ui_led(0, 120, 0, 400);
    }
    heard = c;
    heard_at = now;
    heard_dbm = recent_dbm;
  }
}

static void remotes_draw(void) {
  remotes_poll();
  char s[40] = "";
  if (presses == 0) { /* waves reaching an antenna */
    canvas_fill(63, 26, 2, 20, Black);
    canvas_round_fill(60, 20, 8, 8, 2, Black);
    for (int i = 0; i < 3; i++) {
      int r = 34 - (int)((ui_frame() / 2U + (uint32_t)i * 8U) % 24U);
      for (int side = -1; side <= 1; side += 2) {
        int x = 64 + side * r;
        for (int thick = 0; thick < 2; thick++) {
          canvas_line(x + thick, 18, x + side * 3 + thick, 24, Black);
          canvas_line(x + side * 3 + thick, 24, x + thick, 30, Black);
        }
      }
    }
    text_center(64, 45, "Press a remote", Black);
    return;
  }
  uint32_t since = systick_millis() - heard_at;
  if (since < 400U) { /* receiving right now */
    canvas_fill(0, 12, 3, 41, Black);
  }
  text_bold(6, 14, subghz_remote_name(&heard), Black);
  if (heard.kind == RemoteRolling) {
    text_bold(6, 27, "Changes each press", Black);
    text_bold(6, 39, "Not stored", Black);
    return;
  }
  if (heard.kind == RemoteUnknown) {
    str_add_int(s, heard.pulses);
    str_add(s, " pulses");
    text_bold(6, 27, s, Black);
  } else {
    str_add_hex(s, heard.code, heard.bits == 24 ? 6 : 4);
    text_big(6, 25, s, 2, Black);
    s[0] = '\0';
    str_add_int(s, heard.bits);
    str_add(s, " bits");
    text_right(126, 27, s, Black);
  }
  s[0] = '\0';
  str_add(s, "Presses: ");
  str_add_int(s, presses);
  text_bold(6, 43, s, Black);
  s[0] = '\0';
  str_add_int(s, heard_dbm);
  str_add(s, " dBm");
  text_right(126, 43, s, Black);
}

static void subghz_sample(void) {
  if (view == Sweep) {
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
  char s[32] = "";
  add_mhz(s, BANDS[band].khz);
  str_add(s, " MHz");
  ui_header(view == Sweep ? "Sweep" : view == Meter ? "Signal" : "Remotes", s);
  text_bold(2, 55, "<", Black);
  text_center(64, 55, view == Meter ? "OK: sweep" : view == Sweep ? "OK: remotes" : "OK: signal", Black);
  text_right(126, 55, ">", Black);
  if (view == Remotes) {
    remotes_draw();
    return;
  }
  subghz_sample();
  bool sweeping = view == Sweep;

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
}

static void subghz_event(const InputEvent *e) {
  int d = ui_step(e, ButtonRight) ? 1 : ui_step(e, ButtonLeft) ? -1 : 0;
  if (d) {
    band = (band + d + BAND_COUNT) % BAND_COUNT;
    notify_haptic(10);
    presses = 0;
    plot_reset();
  } else if (ui_tap(e, ButtonOk)) {
    if (view == Remotes) { /* back to the settings the other views use */
      cc1101_listen_stop();
      cc1101_reset();
    }
    view = (View)((view + 1) % VIEWS);
    presses = 0;
    notify_haptic(15);
    plot_reset();
  } else if (ui_tap(e, ButtonBack)) {
    notify_tune(TUNE_BACK);
    nav_pop();
  }
}

const Screen SUBGHZ_SCREEN = {subghz_enter, subghz_leave, subghz_draw, subghz_event, true};
