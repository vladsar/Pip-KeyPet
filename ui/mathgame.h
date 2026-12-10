/* «Математика»: 100 levels of mental sums, timed for stars, and a 60 s blitz (ui/mathgame.c). */
#pragma once
#include "lvgl.h"
#include <stdbool.h>
#include <stddef.h>

void math_open(lv_obj_t *scr);
void math_close(void);
bool math_button(int id);
/* for the sims' checks */
int math_passed(void);
int math_screen(void);  /* 0 menu, 1 confirm, 2 playing, 3 result */
int math_right(void);   /* the index (0..3, left to right, top row first) of the right answer now */
int math_example(int level, char *text, size_t n); /* one example of that level; returns its answer */
void math_tap(bool right); /* tap the right answer, or a wrong one */
