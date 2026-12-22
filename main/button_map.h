/* SPDX-License-Identifier: MIT */
/*
 * What each gamepad button does, one table per controller mode. The phone
 * panel edits it while playing. No Bluetooth, no ESP-IDF.
 */
#ifndef BUTTON_MAP_H
#define BUTTON_MAP_H

#include <stdbool.h>
#include <stdint.h>

#include "controller/uni_gamepad.h"
#include "wiimote_ids.h"

/** What the Wii sees. The values are stored in NVS: do not renumber. */
typedef enum {
    CONTROLLER_MODE_REMOTE = 0, /**< Wii Remote alone, held sideways. */
    CONTROLLER_MODE_CLASSIC,    /**< Wii Remote + Classic Controller. */
    CONTROLLER_MODE_NUNCHUK,    /**< Wii Remote + Nunchuk. */
    CONTROLLER_MODE_COUNT
} controller_mode_t;

/** Gamepad buttons by position. Stored in NVS and known to web/index.html: do
 * not renumber. Home is not here: it always is HOME. */
typedef enum {
    PAD_UP = 0,
    PAD_DOWN,
    PAD_LEFT,
    PAD_RIGHT,
    PAD_SOUTH,
    PAD_EAST,
    PAD_WEST,
    PAD_NORTH,
    PAD_L1,
    PAD_R1,
    PAD_L2,
    PAD_R2,
    PAD_L3,
    PAD_R3,
    PAD_SELECT,
    PAD_START,
    PAD_BUTTON_COUNT
} pad_button_t;

/** What a button can do. Same numbering rule as pad_button_t. */
typedef enum {
    ACTION_NONE = 0,
    ACTION_UP, /**< Directions as the player sees them. */
    ACTION_DOWN,
    ACTION_LEFT,
    ACTION_RIGHT,
    ACTION_A,
    ACTION_B,
    ACTION_ONE,
    ACTION_TWO,
    ACTION_PLUS,
    ACTION_MINUS,
    ACTION_HOME,
    ACTION_C,
    ACTION_Z,
    ACTION_X,
    ACTION_Y,
    ACTION_L,
    ACTION_R,
    ACTION_ZL,
    ACTION_ZR,
    ACTION_SHAKE,
    ACTION_SHAKE_NUNCHUK,
    ACTION_CENTER_POINTER,
    ACTION_TILT_SIDES, /**< While held, only this axis tilts. */
    ACTION_TILT_FRONT,
    ACTION_SWITCH_POINTER, /**< Gyroscope or right stick alone. */
    ACTION_TILT_LEFT, /**< Tilts the remote; L2 and R2 as far as they are pressed. */
    ACTION_TILT_RIGHT,
    ACTION_COUNT
} wii_action_t;

typedef struct {
    uint8_t actions[CONTROLLER_MODE_COUNT][PAD_BUTTON_COUNT]; /**< wii_action_t */
} button_map_t;

void button_map_reset(button_map_t *map, controller_mode_t mode);
void button_map_reset_all(button_map_t *map);
/** False when the mode, the button or the action does not exist there. */
bool button_map_set(button_map_t *map, uint8_t mode, uint8_t button, uint8_t action);
/** Replaces whatever is not valid with its default, e.g. after loading. */
void button_map_repair(button_map_t *map);

bool action_exists(controller_mode_t mode, uint8_t action);
/** The Wii button of an action, or WIIMOTE_BUTTON_COUNT when it is not one. */
wiimote_button_t action_button(controller_mode_t mode, wii_action_t action);

/** How far a button is pressed, 0..1. Only L2 and R2 have values in between. */
float pad_button_level(const uni_gamepad_t *gp, pad_button_t button);

#endif
