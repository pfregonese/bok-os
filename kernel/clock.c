/*
 * Early clock bring-up: HSE(32MHz) -> main PLL -> SYSCLK(64MHz).
 *
 * Reset_Handler calls SystemInit() before .data/.bss are initialized, so SystemInit()
 * itself stays empty (register-only work would be safe there too, but keeping the split
 * matches convention and keeps the reset path easy to reason about). clock_init() is
 * called explicitly from main() once the C runtime is up.
 *
 * Every register field and divider value below was cross-checked against two independent
 * ST sources rather than typed from memory:
 *   - the actual Flipper Zero firmware's furi_hal_clock.c (confirms this exact HSE/PLL
 *     configuration — PLLM=/2, PLLN=8, PLLR=/2, 64MHz, FLASH_LATENCY_3 — is what runs on
 *     this hardware today), and
 *   - ST's stm32wbxx_ll_rcc.h (confirms the literal bit encodings: e.g. LL_RCC_PLLR_DIV_2
 *     is only RCC_PLLCFGR_PLLR_0, not the "(R/2)-1" pattern that'd be the naive guess).
 *
 * CPU2's AHB prescaler (RCC_EXTCFGR.C2HPRE) is set here too, to /2, even though Bok OS
 * doesn't talk to CPU2 in v1. This isn't "touching CPU2" in the sense the hard constraints
 * warn about — it's CPU1 keeping CPU2's *own* already-running radio stack within the clock
 * spec it expects (32MHz) once CPU1 raises the shared SYSCLK to 64MHz. Skipping this would
 * silently overclock the radio core on real hardware. Set once here, then never touched
 * again — matching the official firmware's own comment at this exact point.
 */

#include "stm32wb55xx.h"

void SystemInit(void) {
}

void clock_init(void) {
  /* 1. Enable HSE (32MHz crystal), wait for it to stabilize. */
  RCC->CR |= RCC_CR_HSEON;
  while (!(RCC->CR & RCC_CR_HSERDY)) {
  }

  /* 2. CPU1 AHB prescaler = not divided (HCLK1 = SYSCLK = 64MHz once switched).
   *    CPU2 AHB prescaler = /2 (HCLK2 = 32MHz) -- see note above. Both must be set
   *    before the switch to PLL below, matching the reference sequence. */
  RCC->CFGR = (RCC->CFGR & ~RCC_CFGR_HPRE_Msk); /* HPRE = 0b0000 = not divided */
  RCC->EXTCFGR = (RCC->EXTCFGR & ~RCC_EXTCFGR_C2HPRE_Msk) | RCC_EXTCFGR_C2HPRE_3; /* /2 */

  /* 3. Configure the main PLL: source = HSE, M = /2, N = 8, R = /2.
   *    VCO input  = 32MHz / 2 = 16MHz  (datasheet range: 2.66-16MHz -- at the top edge)
   *    VCO output = 16MHz * 8 = 128MHz (datasheet range: 96-344MHz)
   *    PLLCLK     = 128MHz / 2 = 64MHz
   *    PLLCFGR must be written while the PLL is off (RCC_CR_PLLON = 0, true here --
   *    nothing has enabled it yet since reset). */
  RCC->PLLCFGR = (RCC_PLLCFGR_PLLSRC_1 | RCC_PLLCFGR_PLLSRC_0) /* PLLSRC = HSE */
                 | RCC_PLLCFGR_PLLM_0                          /* PLLM = /2    */
                 | (8U << RCC_PLLCFGR_PLLN_Pos)                /* PLLN = 8     */
                 | RCC_PLLCFGR_PLLR_0;                         /* PLLR = /2    */

  /* 4. Start the PLL, then enable its SYSCLK output tap (PLLREN) -- two separate
   *    steps, matching the reference: the PLL core can be running before its output
   *    is gated onto the SYSCLK domain. */
  RCC->CR |= RCC_CR_PLLON;
  RCC->PLLCFGR |= RCC_PLLCFGR_PLLREN;
  while (!(RCC->CR & RCC_CR_PLLRDY)) {
  }

  /* 5. Flash needs 3 wait states at 64MHz in voltage range 1 (the reset default range)
   *    before SYSCLK is actually switched to the PLL. */
  FLASH->ACR = (FLASH->ACR & ~FLASH_ACR_LATENCY_Msk) | FLASH_ACR_LATENCY_3WS;
  while ((FLASH->ACR & FLASH_ACR_LATENCY_Msk) != FLASH_ACR_LATENCY_3WS) {
  }

  /* 6. Switch SYSCLK source to the PLL and wait for the switch to take effect. */
  RCC->CFGR = (RCC->CFGR & ~RCC_CFGR_SW_Msk) | RCC_CFGR_SW_0 | RCC_CFGR_SW_1;
  while ((RCC->CFGR & RCC_CFGR_SWS_Msk) != (RCC_CFGR_SWS_0 | RCC_CFGR_SWS_1)) {
  }

  /* 7. Shared AHB4 bus prescaler = not divided. APB1/APB2 are left at their reset
   *    default of 0 (not divided), which is what we want and don't need to restate. */
  RCC->EXTCFGR = (RCC->EXTCFGR & ~RCC_EXTCFGR_SHDHPRE_Msk);
}
