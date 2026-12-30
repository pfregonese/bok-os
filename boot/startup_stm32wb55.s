/*
 * Bok OS startup code — STM32WB55RG, CPU1 (Cortex-M4) side only.
 *
 * Sets the initial stack pointer, copies .data from flash to RAM, zeroes .bss,
 * calls SystemInit(), then calls main(). Does not touch CPU2 or SRAM2 — see
 * docs/HARDWARE.md and boot/linker.ld for why.
 *
 * The vector table layout below (both the 16 fixed Cortex-M4 core exceptions and the
 * STM32WB55-specific peripheral IRQ ordering from WWDG_IRQHandler onward) is a hardware
 * fact dictated by the silicon, not an OS design choice — cross-checked against ST's own
 * CMSIS vector table for this exact part (vendor/cmsis-wb) rather than typed from memory,
 * since a single misordered entry here means every interrupt invokes the wrong handler.
 */

  .syntax unified
  .cpu cortex-m4
  .fpu fpv4-sp-d16
  .thumb

  .global  Reset_Handler
  .global  vector_table

  .word _sidata
  .word _sdata
  .word _edata
  .word _sbss
  .word _ebss
  .word _estack

/* ---------------------------------------------------------------------------------- */
/* Reset handler                                                                       */
/* ---------------------------------------------------------------------------------- */
  .section .text.Reset_Handler
  .weak Reset_Handler
  .type Reset_Handler, %function
Reset_Handler:
  ldr   r0, =_estack
  mov   sp, r0

  bl    SystemInit

  /* Copy .data: flash -> RAM1 */
  ldr   r0, =_sdata
  ldr   r1, =_edata
  ldr   r2, =_sidata
copy_data_loop:
  cmp   r0, r1
  bcs   copy_data_done
  ldr   r3, [r2], #4
  str   r3, [r0], #4
  b     copy_data_loop
copy_data_done:

  /* Zero .bss */
  ldr   r0, =_sbss
  ldr   r1, =_ebss
  movs  r2, #0
zero_bss_loop:
  cmp   r0, r1
  bcs   zero_bss_done
  str   r2, [r0], #4
  b     zero_bss_loop
zero_bss_done:

  bl    main

hang:
  b     hang
  .size Reset_Handler, .-Reset_Handler

/* ---------------------------------------------------------------------------------- */
/* Default handler: anything unhandled parks the core here instead of running off into */
/* undefined behavior. A debugger stopped in Default_Handler with a known LR is the    */
/* whole point — do not get clever and make this do anything else.                    */
/* ---------------------------------------------------------------------------------- */
  .section .text.Default_Handler
  .type Default_Handler, %function
Default_Handler:
  b     Default_Handler
  .size Default_Handler, .-Default_Handler

/* ---------------------------------------------------------------------------------- */
/* Vector table                                                                        */
/* ---------------------------------------------------------------------------------- */
  .section .isr_vector,"a",%progbits
  .type vector_table, %object
vector_table:
  .word _estack
  .word Reset_Handler
  .word NMI_Handler
  .word HardFault_Handler
  .word MemManage_Handler
  .word BusFault_Handler
  .word UsageFault_Handler
  .word 0
  .word 0
  .word 0
  .word 0
  .word SVC_Handler
  .word DebugMon_Handler
  .word 0
  .word PendSV_Handler
  .word SysTick_Handler
  /* --- STM32WB55-specific IRQs below; order confirmed against vendor/cmsis-wb --- */
  .word WWDG_IRQHandler
  .word PVD_PVM_IRQHandler
  .word TAMP_STAMP_LSECSS_IRQHandler
  .word RTC_WKUP_IRQHandler
  .word FLASH_IRQHandler
  .word RCC_IRQHandler
  .word EXTI0_IRQHandler
  .word EXTI1_IRQHandler
  .word EXTI2_IRQHandler
  .word EXTI3_IRQHandler
  .word EXTI4_IRQHandler
  .word DMA1_Channel1_IRQHandler
  .word DMA1_Channel2_IRQHandler
  .word DMA1_Channel3_IRQHandler
  .word DMA1_Channel4_IRQHandler
  .word DMA1_Channel5_IRQHandler
  .word DMA1_Channel6_IRQHandler
  .word DMA1_Channel7_IRQHandler
  .word ADC1_IRQHandler
  .word USB_HP_IRQHandler
  .word USB_LP_IRQHandler
  .word C2SEV_PWR_C2H_IRQHandler
  .word COMP_IRQHandler
  .word EXTI9_5_IRQHandler
  .word TIM1_BRK_IRQHandler
  .word TIM1_UP_TIM16_IRQHandler
  .word TIM1_TRG_COM_TIM17_IRQHandler
  .word TIM1_CC_IRQHandler
  .word TIM2_IRQHandler
  .word PKA_IRQHandler
  .word I2C1_EV_IRQHandler
  .word I2C1_ER_IRQHandler
  .word I2C3_EV_IRQHandler
  .word I2C3_ER_IRQHandler
  .word SPI1_IRQHandler
  .word SPI2_IRQHandler
  .word USART1_IRQHandler
  .word LPUART1_IRQHandler
  .word SAI1_IRQHandler
  .word TSC_IRQHandler
  .word EXTI15_10_IRQHandler
  .word RTC_Alarm_IRQHandler
  .word CRS_IRQHandler
  .word PWR_SOTF_BLEACT_802ACT_RFPHASE_IRQHandler
  .word IPCC_C1_RX_IRQHandler
  .word IPCC_C1_TX_IRQHandler
  .word HSEM_IRQHandler
  .word LPTIM1_IRQHandler
  .word LPTIM2_IRQHandler
  .word LCD_IRQHandler
  .word QUADSPI_IRQHandler
  .word AES1_IRQHandler
  .word AES2_IRQHandler
  .word RNG_IRQHandler
  .word FPU_IRQHandler
  .word DMA2_Channel1_IRQHandler
  .word DMA2_Channel2_IRQHandler
  .word DMA2_Channel3_IRQHandler
  .word DMA2_Channel4_IRQHandler
  .word DMA2_Channel5_IRQHandler
  .word DMA2_Channel6_IRQHandler
  .word DMA2_Channel7_IRQHandler
  .word DMAMUX1_OVR_IRQHandler
  .size vector_table, .-vector_table

/* ---------------------------------------------------------------------------------- */
/* Weak aliases: every handler defaults to Default_Handler until a driver provides its */
/* own definition (plain C function, same name, no attribute needed — the weak alias   */
/* here is what gets overridden).                                                      */
/* ---------------------------------------------------------------------------------- */
.macro weak_alias name
  .weak \name
  .thumb_set \name, Default_Handler
.endm

  weak_alias NMI_Handler
  weak_alias HardFault_Handler
  weak_alias MemManage_Handler
  weak_alias BusFault_Handler
  weak_alias UsageFault_Handler
  weak_alias SVC_Handler
  weak_alias DebugMon_Handler
  weak_alias PendSV_Handler
  weak_alias SysTick_Handler
  weak_alias WWDG_IRQHandler
  weak_alias PVD_PVM_IRQHandler
  weak_alias TAMP_STAMP_LSECSS_IRQHandler
  weak_alias RTC_WKUP_IRQHandler
  weak_alias FLASH_IRQHandler
  weak_alias RCC_IRQHandler
  weak_alias EXTI0_IRQHandler
  weak_alias EXTI1_IRQHandler
  weak_alias EXTI2_IRQHandler
  weak_alias EXTI3_IRQHandler
  weak_alias EXTI4_IRQHandler
  weak_alias DMA1_Channel1_IRQHandler
  weak_alias DMA1_Channel2_IRQHandler
  weak_alias DMA1_Channel3_IRQHandler
  weak_alias DMA1_Channel4_IRQHandler
  weak_alias DMA1_Channel5_IRQHandler
  weak_alias DMA1_Channel6_IRQHandler
  weak_alias DMA1_Channel7_IRQHandler
  weak_alias ADC1_IRQHandler
  weak_alias USB_HP_IRQHandler
  weak_alias USB_LP_IRQHandler
  weak_alias C2SEV_PWR_C2H_IRQHandler
  weak_alias COMP_IRQHandler
  weak_alias EXTI9_5_IRQHandler
  weak_alias TIM1_BRK_IRQHandler
  weak_alias TIM1_UP_TIM16_IRQHandler
  weak_alias TIM1_TRG_COM_TIM17_IRQHandler
  weak_alias TIM1_CC_IRQHandler
  weak_alias TIM2_IRQHandler
  weak_alias PKA_IRQHandler
  weak_alias I2C1_EV_IRQHandler
  weak_alias I2C1_ER_IRQHandler
  weak_alias I2C3_EV_IRQHandler
  weak_alias I2C3_ER_IRQHandler
  weak_alias SPI1_IRQHandler
  weak_alias SPI2_IRQHandler
  weak_alias USART1_IRQHandler
  weak_alias LPUART1_IRQHandler
  weak_alias SAI1_IRQHandler
  weak_alias TSC_IRQHandler
  weak_alias EXTI15_10_IRQHandler
  weak_alias RTC_Alarm_IRQHandler
  weak_alias CRS_IRQHandler
  weak_alias PWR_SOTF_BLEACT_802ACT_RFPHASE_IRQHandler
  weak_alias IPCC_C1_RX_IRQHandler
  weak_alias IPCC_C1_TX_IRQHandler
  weak_alias HSEM_IRQHandler
  weak_alias LPTIM1_IRQHandler
  weak_alias LPTIM2_IRQHandler
  weak_alias LCD_IRQHandler
  weak_alias QUADSPI_IRQHandler
  weak_alias AES1_IRQHandler
  weak_alias AES2_IRQHandler
  weak_alias RNG_IRQHandler
  weak_alias FPU_IRQHandler
  weak_alias DMA2_Channel1_IRQHandler
  weak_alias DMA2_Channel2_IRQHandler
  weak_alias DMA2_Channel3_IRQHandler
  weak_alias DMA2_Channel4_IRQHandler
  weak_alias DMA2_Channel5_IRQHandler
  weak_alias DMA2_Channel6_IRQHandler
  weak_alias DMA2_Channel7_IRQHandler
  weak_alias DMAMUX1_OVR_IRQHandler
