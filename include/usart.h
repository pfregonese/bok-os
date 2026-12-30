#pragma once

/* Debug console on USART1 (PB6=TX, PB7=RX, AF7) -- the pins broken out on the Flipper's
 * GPIO header. Plug a USB-serial adapter in to see this. See docs/HARDWARE.md for how
 * these pins/AF number were confirmed. */

void usart1_init(void);
void usart1_putc(char c);
void usart1_puts(const char *s);
