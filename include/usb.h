#pragma once
#include <stdbool.h>

/* A USB serial port (CDC-ACM): the Mac shows it as /dev/cu.usbmodembok_... */
void usb_init(void);
/* Something on the other end has the port open. */
bool usb_connected(void);
/* Returns how many bytes were waiting, up to max. Never blocks. */
int usb_read(void *buf, int max);
/* Blocks until everything is handed over. False if the other end stopped listening. */
bool usb_write(const void *buf, int len);
