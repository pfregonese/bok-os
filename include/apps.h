#pragma once
#include "ui.h"

/* Every screen reachable from the menu. */
extern const Screen HOME_SCREEN, MENU_SCREEN, SUBGHZ_SCREEN, IR_SCREEN, NFC_SCREEN, FILES_SCREEN,
    CLOCK_SCREEN, GAMES_SCREEN, SETTINGS_SCREEN, ABOUT_SCREEN, SET_TIME_SCREEN, TURN_OFF_SCREEN;

/* kernel/hen.c: the mascot. Poses combine freely. */
typedef struct {
  bool blink, mirror, asleep;
  int head_drop; /* 0 = upright .. 7 = pecking the ground */
  int step;      /* walking phase, advances 1 per few pixels; -1 = standing */
  bool airborne;
} HenPose;
#define HEN_W 31
#define HEN_H 31
/* x, y: top-left of the HEN_W x HEN_H box; the feet touch its last row. */
void hen_draw(int x, int y, const HenPose *pose);

uint32_t random_below(uint32_t n);

/* kernel/splash.c: startup animation. Blocks for about 4 seconds, or until OK is pressed. */
void boot_animation(void);
