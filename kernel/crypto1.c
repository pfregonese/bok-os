#include "crypto1.h"

/* Feedback taps: x0 5 9 10 12 14 15 17 19 24 25 27 29 35 39 41 42 43 */
#define TAPS 0x0E882B0AD621ULL

static uint32_t parity64(uint64_t v) {
  uint32_t x = (uint32_t)v ^ (uint32_t)(v >> 32);
  x ^= x >> 16;
  x ^= x >> 8;
  x ^= x >> 4;
  return 0x6996U >> (x & 15U) & 1U;
}

/* The filter's small functions as truth tables; the first input is the low bit of the index. */
static uint32_t fa(uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
  return ((a | b) ^ (a & d)) ^ (c & ((a ^ b) | d));
}
static uint32_t fb(uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
  return ((a & b) | c) ^ ((a ^ b) & (c | d));
}
static uint32_t fc(uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e) {
  return (a | ((b | e) & (d ^ e))) ^ ((a ^ (b & d)) & ((c ^ d) | (b & e)));
}

uint32_t crypto1_peek(const Crypto1 *s) {
  uint32_t lo = (uint32_t)(s->lfsr >> 9), hi = (uint32_t)(s->lfsr >> 33); /* odd bits from 9 */
#define X(w, i) ((w) >> (2 * (i)) & 1U)
  return fc(fa(X(lo, 0), X(lo, 1), X(lo, 2), X(lo, 3)), fb(X(lo, 4), X(lo, 5), X(lo, 6), X(lo, 7)),
            fb(X(lo, 8), X(lo, 9), X(lo, 10), X(lo, 11)), fa(X(hi, 0), X(hi, 1), X(hi, 2), X(hi, 3)),
            fb(X(hi, 4), X(hi, 5), X(hi, 6), X(hi, 7)));
#undef X
}

uint32_t crypto1_bit(Crypto1 *s, uint32_t in) {
  uint32_t out = crypto1_peek(s);
  s->lfsr = s->lfsr >> 1 | (uint64_t)(parity64(s->lfsr & TAPS) ^ (in & 1U)) << 47;
  return out;
}

uint32_t crypto1_word(Crypto1 *s, uint32_t in) {
  uint32_t out = 0;
  for (int i = 0; i < 32; i++) {
    out |= crypto1_bit(s, in >> i) << i;
  }
  return out;
}

void crypto1_init(Crypto1 *s, const uint8_t key[6]) {
  s->lfsr = 0;
  for (int i = 5; i >= 0; i--) {
    s->lfsr = s->lfsr << 8 | key[i];
  }
}

uint32_t crypto1_nonce_after(uint32_t n, int steps) {
  while (steps-- > 0) {
    n = n >> 1 | ((n >> 16 ^ n >> 18 ^ n >> 19 ^ n >> 21) & 1U) << 31;
  }
  return n;
}
