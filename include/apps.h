#pragma once
#include "ui.h"

/* Every screen reachable from the menu. */
extern const Screen HOME_SCREEN, MENU_SCREEN, SUBGHZ_SCREEN, IR_SCREEN, NFC_SCREEN, FILES_SCREEN,
    CLOCK_SCREEN, GAMES_SCREEN, SETTINGS_SCREEN, ABOUT_SCREEN, SET_TIME_SCREEN, TURN_OFF_SCREEN, LOCK_SCREEN, SET_PIN_SCREEN;

/* kernel/hen.c: the mascot. Poses combine freely. */
typedef struct {
  bool blink, mirror, asleep;
  int head_drop; /* 0 = upright .. 7 = pecking the ground */
  int step;      /* walking phase, advances 1 per few pixels; -1 = standing */
  bool airborne;
  bool flap;  /* wings out */
  bool crown; /* earned at the top level */
} HenPose;
#define HEN_W 31
#define HEN_H 31
/* x, y: top-left of the HEN_W x HEN_H box; the feet touch its last row. */
void hen_draw(int x, int y, const HenPose *pose);

/* A chick that has hatched, 11x10; x, y: top left. */
void chick_draw(int x, int y, bool mirror, int step);

/* Levels grow with every kernel of corn she has ever eaten, and never go down. */
#define HEN_LEVELS 7
int hen_level(void); /* 1 .. HEN_LEVELS */
const char *hen_rank(int level);
int hen_meals_for(int level);

uint32_t random_below(uint32_t n);

/* Where she stands when the home screen opens: the startup animation ends there. */
#define HOME_HEN_X 30

/* kernel/splash.c: startup animation. Blocks for about 5 seconds, or until OK is pressed. */
void boot_animation(void);
