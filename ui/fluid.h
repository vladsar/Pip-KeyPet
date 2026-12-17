/* «Жидкость»: a runny liquid in a round LED matrix, poured by the accelerometer; a tap picks a colour and the dots'
   size (ui/fluid.c). */
#pragma once
#include "lvgl.h"
#include <stdbool.h>

void fluid_open(lv_obj_t *scr);
void fluid_close(void);
void fluid_imu(float ax, float ay, float az, float dt);
bool fluid_button(int id);
/* for the sims' checks */
int fluid_drops(void);      /* all the drops (-1: not open) */
int fluid_drops_low(void);  /* in the lower half */
int fluid_drops_left(void); /* in the left half */
bool fluid_picker(void);
