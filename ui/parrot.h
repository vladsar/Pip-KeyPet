/* The parrot (Повторюшка): say something and Pip says it back in a squeaky voice. Pure C, no LVGL.
   The UI turns it on and off and shows parrot_state(); the board's mic task feeds it with parrot_feed(), which records
   one phrase (it starts on a voice, ends on 0.7 s of quiet or after 5 s) and plays it back through voice.c, faster. */
#pragma once
#include <stdbool.h>
#include <stdint.h>

enum { PARROT_OFF, PARROT_LISTEN, PARROT_REC, PARROT_PLAY };

void parrot_start(void);
void parrot_stop(void);
bool parrot_on(void);
int parrot_state(void);
float parrot_level(void); /* 0..1: the voice coming in (recording) or going out (playing) */
int parrot_count(void);   /* phrases said back since it started */
void parrot_feed(const int16_t *pcm, int n, int rate);
