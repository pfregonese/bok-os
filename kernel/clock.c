/*
 * Early clock bring-up. Reset_Handler calls SystemInit() before copying .data/.bss,
 * so this must not touch any variable that lives in RAM yet — registers only.
 *
 * Currently a stub: runs on the default HSI16 reset clock, which is enough to get
 * Milestone 1 (toggle a GPIO) working without needing the PLL/HSE configured yet.
 * Milestone 1 fills this in with the real HSE(32MHz) -> PLL -> SYSCLK tree, per
 * docs/ROADMAP.md.
 */

void SystemInit(void) {
}
