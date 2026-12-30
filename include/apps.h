#pragma once

/* Pushes Bok OS's main menu as the root screen. Call once, after screen.c's stack is
 * otherwise empty, before the GUI loop starts calling screen_run_once(). */
void apps_start(void);
