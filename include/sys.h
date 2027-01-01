#pragma once
#include <stdbool.h>
#include <stdint.h>

/* Restarts into ST's ROM USB bootloader, so flashing needs no button combo. */
void sys_enter_update_mode(void) __attribute__((noreturn));
void sys_restart(void) __attribute__((noreturn));

/* Watchdog: if the GUI loop stops for ~16s, the device restarts by itself. */
void sys_watchdog_start(void);
void sys_watchdog_feed(void);

/* True once, on the first call after a boot that followed a crash or hang. */
bool sys_recovered_from_crash(void);
/* Call once the system has been up long enough to count as a good boot. */
void sys_mark_healthy(void);
