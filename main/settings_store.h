/* SPDX-License-Identifier: MIT */
/* What the adapter remembers in NVS besides the Bluetooth pairings. */
#ifndef SETTINGS_STORE_H
#define SETTINGS_STORE_H

#include <stdbool.h>
#include <stdint.h>

#include "profile.h"

typedef struct {
    uint8_t red, green, blue;
} light_color_t;

/** Loads the list and the active profile. Settings of older firmware become slot 0. */
void settings_load_profiles(profile_list_t *list, profile_t *active);
bool settings_load_profile(uint8_t slot, profile_t *out);
void settings_save_profile(uint8_t slot, const profile_t *profile);
void settings_erase_profile(uint8_t slot);
void settings_save_active_slot(uint8_t slot);

/** Leaves the colors alone when none are stored. */
void settings_load_colors(light_color_t colors[CONTROLLER_MODE_COUNT]);
void settings_save_colors(const light_color_t colors[CONTROLLER_MODE_COUNT]);

/** 1 yes, 0 no, -1 not stored yet. */
int8_t settings_load_gamepad_known(void);
void settings_save_gamepad_known(bool known);

#endif
