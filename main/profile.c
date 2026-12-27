/* SPDX-License-Identifier: MIT */
#include "profile.h"

#include <string.h>

void profile_reset(profile_t *profile)
{
    *profile = (profile_t){
        .name = PROFILE_DEFAULT_NAME,
        .mode = PROFILE_DEFAULT_MODE,
        .tilt_step_deg = TILT_STEP_DEFAULT,
        .tilt_axis = TILT_AXIS_ALL,
        .pointer_source = POINTER_SOURCE_BOTH,
        .button_tilt_deg = BUTTON_TILT_DEFAULT,
        .stick_deadzones = {STICK_DEADZONE_DEFAULT, STICK_DEADZONE_DEFAULT},
    };
    button_map_reset_all(&profile->buttons);
}

bool stick_deadzone_is_valid(uint8_t percent)
{
    return percent >= STICK_DEADZONE_MIN && percent <= STICK_DEADZONE_MAX;
}

static void repair_deadzone(uint8_t *percent)
{
    if (!stick_deadzone_is_valid(*percent)) {
        *percent = STICK_DEADZONE_DEFAULT;
    }
}

void profile_repair(profile_t *profile)
{
    if (profile->name[0] == '\0') {
        profile_set_name(profile, (const uint8_t *)PROFILE_DEFAULT_NAME, strlen(PROFILE_DEFAULT_NAME));
    }
    if (profile->mode >= CONTROLLER_MODE_COUNT) {
        profile->mode = PROFILE_DEFAULT_MODE;
    }
    if (profile->tilt_step_deg > TILT_STEP_MAX) {
        profile->tilt_step_deg = TILT_STEP_DEFAULT;
    }
    if (profile->tilt_axis >= TILT_AXIS_COUNT) {
        profile->tilt_axis = TILT_AXIS_ALL;
    }
    if (profile->pointer_source >= POINTER_SOURCE_COUNT) {
        profile->pointer_source = POINTER_SOURCE_BOTH;
    }
    if (profile->button_tilt_deg == 0 || profile->button_tilt_deg > BUTTON_TILT_MAX) {
        profile->button_tilt_deg = BUTTON_TILT_DEFAULT;
    }
    repair_deadzone(&profile->stick_deadzones.left);
    repair_deadzone(&profile->stick_deadzones.right);
    button_map_repair(&profile->buttons);
}

bool profile_set_name(profile_t *profile, const uint8_t *name, size_t size)
{
    if (size == 0 || size > PROFILE_NAME_SIZE || memchr(name, '\0', size) != NULL) {
        return false;
    }
    memset(profile->name, 0, sizeof(profile->name));
    memcpy(profile->name, name, size);
    return true;
}

bool profile_exists(const profile_list_t *list, uint8_t slot)
{
    return slot < PROFILE_COUNT && list->names[slot][0] != '\0';
}

uint8_t profile_free_slot(const profile_list_t *list)
{
    uint8_t slot = 1;
    while (slot < PROFILE_COUNT && profile_exists(list, slot)) {
        slot++;
    }
    return slot;
}
