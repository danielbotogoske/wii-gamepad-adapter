/* SPDX-License-Identifier: MIT */
/* Everything a game can have its own version of. No Bluetooth, no ESP-IDF. */
#ifndef PROFILE_H
#define PROFILE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "button_map.h"
#include "input_map.h"

/** Slot 0 always exists. */
#define PROFILE_COUNT 8
/** UTF-8, padded with zeros. With its command byte a name fits one write at the smallest MTU. */
#define PROFILE_NAME_SIZE 18
#define PROFILE_DEFAULT_NAME "Padr\xc3\xa3o"
#define PROFILE_DEFAULT_MODE CONTROLLER_MODE_CLASSIC

/** Stored in NVS as it is: single bytes only. */
typedef struct {
    char name[PROFILE_NAME_SIZE];
    uint8_t mode;          /**< controller_mode_t */
    uint8_t tilt_step_deg; /**< 0..TILT_STEP_MAX */
    uint8_t tilt_axis;     /**< tilt_axis_t */
    button_map_t buttons;
    uint8_t pointer_source; /**< pointer_source_t. New fields go at the end and must mean "as before" when 0. */
    uint8_t button_tilt_deg; /**< 1..BUTTON_TILT_MAX */
    stick_percent_t stick_deadzones; /**< STICK_DEADZONE_MIN..STICK_DEADZONE_MAX each */
} profile_t;

/** What the panel lists. An empty name is a free slot. */
typedef struct {
    uint8_t active;
    char names[PROFILE_COUNT][PROFILE_NAME_SIZE];
} profile_list_t;

void profile_reset(profile_t *profile);
/** Replaces whatever is not valid with its default, e.g. after loading. */
void profile_repair(profile_t *profile);
/** False when the name is empty or too long. */
bool profile_set_name(profile_t *profile, const uint8_t *name, size_t size);

bool stick_deadzone_is_valid(uint8_t percent);

bool profile_exists(const profile_list_t *list, uint8_t slot);
/** PROFILE_COUNT when every slot is taken. */
uint8_t profile_free_slot(const profile_list_t *list);

#endif
