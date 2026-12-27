/* SPDX-License-Identifier: MIT */
/* What the adapter remembers in NVS besides the Bluetooth pairings. */
#ifndef SETTINGS_STORE_H
#define SETTINGS_STORE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "light_color.h"
#include "profile.h"

/** Loads the list and the active profile. Settings of older firmware become slot 0. */
void settings_load_profiles(profile_list_t *list, profile_t *active);
bool settings_load_profile(uint8_t slot, profile_t *out);
void settings_save_profile(uint8_t slot, const profile_t *profile);
void settings_erase_profile(uint8_t slot);
void settings_save_active_slot(uint8_t slot);

/** Leaves the colors alone when none are stored. */
void settings_load_colors(light_color_t colors[CONTROLLER_MODE_COUNT]);
void settings_save_colors(const light_color_t colors[CONTROLLER_MODE_COUNT]);

/** Percent, for all modes. */
uint8_t settings_load_brightness(void);
void settings_save_brightness(uint8_t percent);
/** Percent, 0 = the gamepad does not speak. */
uint8_t settings_load_voice_volume(uint8_t missing);
void settings_save_voice_volume(uint8_t percent);

/** How often things are sent. Stored in NVS as it is: single bytes only. */
typedef struct {
    uint8_t wii_period_ms;
    uint8_t wii_queue;         /**< Reports that may wait for the radio; 0 = no limit. */
    uint8_t gamepad_period_ms; /**< DualShock 4 only. */
} radio_timing_t;

#define RADIO_TIMING_DEFAULT ((radio_timing_t){.wii_period_ms = 5, .wii_queue = 0, .gamepad_period_ms = 5})

bool radio_timing_is_valid(radio_timing_t timing);
radio_timing_t settings_load_radio_timing(void);
void settings_save_radio_timing(radio_timing_t timing);

/** The last log lines, see session_log.h. Returns the length; 0 when there are none. */
size_t settings_load_log(char *out, size_t size);
void settings_save_log(const char *text, size_t length);

/** 1 yes, 0 no, -1 not stored yet. */
int8_t settings_load_gamepad_known(void);
void settings_save_gamepad_known(bool known);

#endif
