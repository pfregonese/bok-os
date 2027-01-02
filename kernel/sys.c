#include "sys.h"
#include "stm32wb55xx.h"

#define BOOT_MAGIC_UPDATE 0xB0C0DF00U
#define BOOT_MAGIC_CRASH 0xB0C0DEADU
#define BOOT_MAGIC_CLEAN 0xB0C0C1EAU
#define CRASH_COUNT_MAGIC 0xB0C0C000U
#define MAX_CRASHES 3U
#define ROM_BOOTLOADER 0x1FFF0000UL

/* Survive a reset: .noinit is neither loaded nor zeroed at startup. */
static uint32_t boot_magic __attribute__((section(".noinit")));
static uint32_t crash_word __attribute__((section(".noinit")));
static bool recovered;

static uint32_t crash_count(void) {
  return (crash_word & 0xFFFFFF00U) == CRASH_COUNT_MAGIC ? (crash_word & 0xFFU) : 0U;
}

static void jump_to_rom(void) {
  const uint32_t *rom = (const uint32_t *)ROM_BOOTLOADER;
  FLASH->SR = FLASH_SR_OPTVERR; /* errata 2.2.9: set after every reset, upsets the ROM */
  SYSCFG->MEMRMP = SYSCFG_MEMRMP_MEM_MODE_0;
  __DSB();
  __ISB();
  __asm volatile("msr msp, %0\n bx %1" : : "r"(rom[0]), "r"(rom[1]) :);
  __builtin_unreachable();
}

/* Runs straight out of reset, before .data/.bss exist and before any clock or peripheral is
 * touched: the ROM bootloader gets the chip in the state it expects. */
void SystemInit(void) {
  uint32_t magic = boot_magic;
  boot_magic = 0;
  if (magic == BOOT_MAGIC_UPDATE) {
    crash_word = CRASH_COUNT_MAGIC;
    jump_to_rom();
  }
  if (magic != BOOT_MAGIC_CLEAN && magic != BOOT_MAGIC_CRASH) {
    /* The ROM bootloader starts new firmware by jumping to it, with its own clock, USB and
     * interrupt settings still in place. One real reset makes every start the same. The reset
     * flags read below survive it. */
    boot_magic = BOOT_MAGIC_CLEAN;
    __DSB();
    NVIC_SystemReset();
  }
  bool crashed = magic == BOOT_MAGIC_CRASH || (RCC->CSR & RCC_CSR_IWDGRSTF);
  RCC->CSR |= RCC_CSR_RMVF;
  uint32_t count = crashed ? crash_count() + 1U : 0U;
  if (count >= MAX_CRASHES) {
    /* Crash loop: stop trying and wait for new firmware over USB. */
    crash_word = CRASH_COUNT_MAGIC;
    jump_to_rom();
  }
  crash_word = CRASH_COUNT_MAGIC | count;
}

bool sys_recovered_from_crash(void) {
  bool was = crash_count() > 0U && !recovered;
  recovered = true;
  return was;
}

void sys_mark_healthy(void) {
  crash_word = CRASH_COUNT_MAGIC;
}

void sys_enter_update_mode(void) {
  boot_magic = BOOT_MAGIC_UPDATE;
  __DSB();
  NVIC_SystemReset();
}

void sys_restart(void) {
  boot_magic = 0;
  __DSB();
  NVIC_SystemReset();
}

void HardFault_Handler(void) {
  boot_magic = BOOT_MAGIC_CRASH;
  __DSB();
  NVIC_SystemReset();
}

void sys_watchdog_start(void) {
  IWDG->KR = 0xCCCC;
  IWDG->KR = 0x5555;
  IWDG->PR = 6;      /* LSI 32kHz / 256 = 125Hz */
  IWDG->RLR = 2000U; /* 16 seconds */
  IWDG->KR = 0xAAAA;
}

void sys_watchdog_feed(void) {
  IWDG->KR = 0xAAAA;
}
