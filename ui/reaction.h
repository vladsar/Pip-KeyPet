/* «Реакция»: tap the moment the circle turns green; five rounds, milliseconds, records (ui/reaction.c). */
#pragma once
#include "lvgl.h"
#include <stdbool.h>

void reaction_open(lv_obj_t *scr);
void reaction_close(void);
bool reaction_button(int id);
/* for the sims' checks */
enum { REACT_WAIT, REACT_GO, REACT_EARLY, REACT_SHOWN };
int reaction_screen(void); /* 0 menu, 1 confirm, 2 playing, 3 result */
int reaction_state(void);  /* REACT_* while playing, -1 otherwise */
int reaction_round(void);  /* rounds done */
int reaction_best(void);   /* the best average, ms (0: none) */
void reaction_press(void); /* a tap, as on the screen */
