#ifndef CHARGE_DRAW_H
#define CHARGE_DRAW_H
#include <stdint.h>
#include <stdbool.h>
/* R1 compact RGB565 frame, 480 by 800. */
bool charge_draw(uint16_t *pixels, int level);
#endif
