/* SPDX-License-Identifier: MIT */
#include "light_color.h"

/* Rounds up: a color only goes dark when the brightness is 0. */
static uint8_t dimmed(uint8_t part, uint8_t brightness)
{
    const uint32_t full = LIGHT_BRIGHTNESS_MAX * LIGHT_BRIGHTNESS_MAX;
    return (uint8_t)(((uint32_t)part * brightness * brightness + full - 1) / full);
}

light_color_t light_color_dimmed(light_color_t color, uint8_t brightness)
{
    return (light_color_t){
        .red = dimmed(color.red, brightness),
        .green = dimmed(color.green, brightness),
        .blue = dimmed(color.blue, brightness),
    };
}
