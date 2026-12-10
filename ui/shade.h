/* The pull from the top edge, over every screen but the menu (on LVGL's top layer):
   pull down from the rim and hold 1 s - the battery's percent drops in;
   pull twice, holding the second - the shade: brightness and the main switches (sound, listening, shaking, eco).
   A single quick pull inside an app still goes back to the menu. Portable LVGL, like the rest of ui/. */
#pragma once
#include <stdbool.h>

void shade_create(void); /* shell_create calls it */
bool shade_close(void);  /* a side button closes it first: true if it was open */
int shade_state(void);   /* 0 nothing, 1 the battery peek, 2 the shade (pipsim's status) */
int shade_brightness(void);
