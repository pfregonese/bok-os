#pragma once
#include <stdbool.h>
#include <stdint.h>

/* The cipher that MIFARE Classic cards use, as published by researchers in 2008 (Nohl et al.;
 * Garcia et al.). It keeps nothing secret any more, but the cards won't talk without it. */
typedef struct {
  uint64_t lfsr; /* bit i is x_i: bit 0 leaves next */
} Crypto1;

void crypto1_init(Crypto1 *s, const uint8_t key[6]);
/* The next keystream bit, without moving on. */
uint32_t crypto1_peek(const Crypto1 *s);
/* Returns the next keystream bit, and mixes `in` into the state. */
uint32_t crypto1_bit(Crypto1 *s, uint32_t in);
/* 32 bits at once, in sending order (bit 0 first). */
uint32_t crypto1_word(Crypto1 *s, uint32_t in);

/* A card's random numbers come from a 16-bit register; this steps it. */
uint32_t crypto1_nonce_after(uint32_t nonce, int steps);
