/* «Найди пару»: a memory game of 4, 6 or 8 pairs, moves and time, records (ui/pairs.c). */
#pragma once
#include "lvgl.h"
#include <stdbool.h>

void pairs_open(lv_obj_t *scr);
void pairs_close(void);
bool pairs_button(int id);
/* for the sims' checks */
int pairs_screen(void); /* 0 menu, 1 confirm, 2 playing, 3 result */
int pairs_found(void);
int pairs_moves(void);
int pairs_best(int level); /* fewest moves, 0: never */
void pairs_tap(int i);     /* a card, as on the screen (row by row) */
int pairs_twin(int i);     /* the card with the same face */
