#ifndef COYOTE_DISPLAYS_H
#define COYOTE_DISPLAYS_H

/* Every display driver; a platform picks one in plat_display(). */

#include "gfx/display.h"

extern display_driver_t display_ili9488_picocalc;   /* PicoCalc, 320 x 320 colour */
extern display_driver_t display_ssd1680;            /* 2.9" e-paper, 296 x 128, black/white/red */
extern display_driver_t display_st7789;             /* 2.0" LCD, 240 x 320 colour */

#endif
