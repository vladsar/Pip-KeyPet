/* Pictures drawn elsewhere (assets/art), turned into C by tools/png2c.py: ARGB8888 squares, bytes B, G, R, A. */
#pragma once
#include <stdint.h>

extern const int glove_art_size; /* a white cartoon glove, the cuff on the left, holding something by its right side */
extern const uint8_t glove_art[];
extern const int hand_art_size; /* an open white glove waving: a right hand, palm on, the cuff at the bottom */
extern const uint8_t hand_art[];

/* the aquarium (tools/aqua2c.py from assets/art/aqua) */
extern const uint8_t aqua_bg[];             /* 466 x 466 RGB565 */
extern const uint8_t *const aqua_fish[3];   /* aqua_fish_w x aqua_fish_h[i] ARGB8888, facing right, nearest first */
extern const int aqua_fish_w, aqua_fish_h[3];
extern const uint8_t *const aqua_front;     /* 466 x 466 RGB565A8 plants in front, or NULL */
