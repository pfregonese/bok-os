/*
 * Bok OS entry point.
 *
 * Milestone 1: clock bring-up runs (HSE -> PLL -> 64MHz SYSCLK, see kernel/clock.c),
 * then idles. Next real step per docs/ROADMAP.md is a GPIO toggle to make the clock
 * change observably true on a scope, not just trusted from the register sequence.
 */

void clock_init(void);

int main(void) {
  clock_init();

  for (;;) {
  }
}
