/* SPDX-License-Identifier: MIT */
/* The gamepad's light bar. No Bluetooth, no ESP-IDF. */
#ifndef LIGHT_COLOR_H
#define LIGHT_COLOR_H

#include <stdint.h>

typedef struct {
    uint8_t red, green, blue;
} light_color_t;

#define LIGHT_BRIGHTNESS_MAX 100 /**< Percent; 0 = off. */

/** Even steps for the eye, which tells dark shades apart better than bright ones. */
light_color_t light_color_dimmed(light_color_t color, uint8_t brightness);

#endif
