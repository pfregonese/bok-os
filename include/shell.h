#pragma once

/* The command line on the USB serial port: see tools/bok.py, or type "help" in any terminal
 * program. Call once per frame, from the GUI task (it reads and writes the SD card). */
void shell_poll(void);
