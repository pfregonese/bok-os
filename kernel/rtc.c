#include "rtc.h"
#include "stm32wb55xx.h"
#include "systick.h"

static int from_bcd(uint32_t v) {
  return (int)((v >> 4) * 10U + (v & 0xFU));
}

static uint32_t to_bcd(int v) {
  return ((uint32_t)(v / 10) << 4) | (uint32_t)(v % 10);
}

static bool wait_set(volatile uint32_t *reg, uint32_t mask, uint32_t timeout_ms) {
  uint32_t start = systick_millis();
  while (!(*reg & mask)) {
    if (systick_millis() - start > timeout_ms) {
      return false;
    }
  }
  return true;
}

bool rtc_get(DateTime *out) {
  RCC->APB1ENR1 |= RCC_APB1ENR1_RTCAPBEN;
  (void)RCC->APB1ENR1;
  if (!(RCC->BDCR & RCC_BDCR_RTCEN) || !(RTC->ISR & RTC_ISR_INITS)) {
    return false;
  }
  uint32_t tr = RTC->TR; /* reading TR freezes DR until DR is read, so the pair matches */
  uint32_t dr = RTC->DR;
  out->hour = from_bcd((tr >> 16) & 0x3FU);
  out->minute = from_bcd((tr >> 8) & 0x7FU);
  out->second = from_bcd(tr & 0x7FU);
  out->year = 2000 + from_bcd((dr >> 16) & 0xFFU);
  out->month = from_bcd((dr >> 8) & 0x1FU);
  out->day = from_bcd(dr & 0x3FU);
  return out->month >= 1 && out->month <= 12 && out->day >= 1;
}

static int weekday(int y, int m, int d) { /* 1 = Monday .. 7 = Sunday */
  static const int t[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
  if (m < 3) {
    y--;
  }
  int w = (y + y / 4 - y / 100 + y / 400 + t[m - 1] + d) % 7;
  return w == 0 ? 7 : w;
}

bool rtc_set(const DateTime *t) {
  RCC->APB1ENR1 |= RCC_APB1ENR1_RTCAPBEN;
  (void)RCC->APB1ENR1;
  PWR->CR1 |= PWR_CR1_DBP; /* unlock the backup domain */
  if (!wait_set(&PWR->CR1, PWR_CR1_DBP, 10)) {
    return false;
  }
  if (!(RCC->BDCR & RCC_BDCR_RTCEN)) {
    /* Never configured: start the 32.768kHz crystal and clock the RTC from it. */
    RCC->BDCR |= RCC_BDCR_LSEON;
    if (!wait_set(&RCC->BDCR, RCC_BDCR_LSERDY, 3000)) {
      return false;
    }
    RCC->BDCR = (RCC->BDCR & ~RCC_BDCR_RTCSEL) | RCC_BDCR_RTCSEL_0;
    RCC->BDCR |= RCC_BDCR_RTCEN;
  }
  RTC->WPR = 0xCA;
  RTC->WPR = 0x53;
  RTC->ISR |= RTC_ISR_INIT;
  bool ok = wait_set(&RTC->ISR, RTC_ISR_INITF, 10);
  if (ok) {
    RTC->PRER = 0xFFU; /* two writes: synchronous, then asynchronous prescaler */
    RTC->PRER = (0x7FUL << 16) | 0xFFU;
    RTC->TR = (to_bcd(t->hour) << 16) | (to_bcd(t->minute) << 8) | to_bcd(t->second);
    RTC->DR = (to_bcd(t->year - 2000) << 16) |
              ((uint32_t)weekday(t->year, t->month, t->day) << 13) | (to_bcd(t->month) << 8) |
              to_bcd(t->day);
    RTC->CR &= ~RTC_CR_FMT; /* 24-hour */
  }
  RTC->ISR &= ~RTC_ISR_INIT;
  RTC->WPR = 0xFF;
  if (ok) { /* let the shadow registers catch up before anyone reads them */
    RTC->ISR &= ~RTC_ISR_RSF;
    wait_set(&RTC->ISR, RTC_ISR_RSF, 10);
  }
  return ok;
}
