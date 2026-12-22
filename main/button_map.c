/* SPDX-License-Identifier: MIT */
#include "button_map.h"

#include <string.h>

/* 1: the Wii's a/b/x/y follow the gamepad's labels instead of positions. */
#define ADAPTER_LABEL_LAYOUT 0

#define NO_BUTTON WIIMOTE_BUTTON_COUNT

static const uint8_t k_defaults[CONTROLLER_MODE_COUNT][PAD_BUTTON_COUNT] = {
    [CONTROLLER_MODE_REMOTE] = {
        [PAD_UP] = ACTION_UP, [PAD_DOWN] = ACTION_DOWN, [PAD_LEFT] = ACTION_LEFT, [PAD_RIGHT] = ACTION_RIGHT,
        [PAD_SOUTH] = ACTION_TWO, [PAD_EAST] = ACTION_A, [PAD_WEST] = ACTION_ONE, [PAD_NORTH] = ACTION_B,
        [PAD_R1] = ACTION_SHAKE, [PAD_R2] = ACTION_B, [PAD_R3] = ACTION_CENTER_POINTER,
        [PAD_SELECT] = ACTION_MINUS, [PAD_START] = ACTION_PLUS,
    },
    /* Nintendo layout: a = east, b = south, x = north, y = west. L/R are the
     * analog triggers, ZL/ZR the small inner buttons. */
    [CONTROLLER_MODE_CLASSIC] = {
        [PAD_UP] = ACTION_UP, [PAD_DOWN] = ACTION_DOWN, [PAD_LEFT] = ACTION_LEFT, [PAD_RIGHT] = ACTION_RIGHT,
#if ADAPTER_LABEL_LAYOUT
        [PAD_SOUTH] = ACTION_A, [PAD_EAST] = ACTION_B, [PAD_WEST] = ACTION_X, [PAD_NORTH] = ACTION_Y,
#else
        [PAD_SOUTH] = ACTION_B, [PAD_EAST] = ACTION_A, [PAD_WEST] = ACTION_Y, [PAD_NORTH] = ACTION_X,
#endif
        [PAD_L1] = ACTION_ZL, [PAD_R1] = ACTION_ZR, [PAD_L2] = ACTION_L, [PAD_R2] = ACTION_R,
        [PAD_SELECT] = ACTION_MINUS, [PAD_START] = ACTION_PLUS,
    },
    [CONTROLLER_MODE_NUNCHUK] = {
        [PAD_UP] = ACTION_UP, [PAD_DOWN] = ACTION_DOWN, [PAD_LEFT] = ACTION_LEFT, [PAD_RIGHT] = ACTION_RIGHT,
        [PAD_SOUTH] = ACTION_A, [PAD_EAST] = ACTION_B, [PAD_WEST] = ACTION_ONE, [PAD_NORTH] = ACTION_TWO,
        [PAD_L1] = ACTION_C, [PAD_L2] = ACTION_Z, [PAD_R1] = ACTION_SHAKE, [PAD_R2] = ACTION_B,
        [PAD_L3] = ACTION_SHAKE_NUNCHUK, [PAD_R3] = ACTION_CENTER_POINTER,
        [PAD_SELECT] = ACTION_MINUS, [PAD_START] = ACTION_PLUS,
    },
};

void button_map_reset(button_map_t *map, controller_mode_t mode)
{
    memcpy(map->actions[mode], k_defaults[mode], sizeof(k_defaults[mode]));
}

void button_map_reset_all(button_map_t *map)
{
    memcpy(map->actions, k_defaults, sizeof(k_defaults));
}

bool button_map_set(button_map_t *map, uint8_t mode, uint8_t button, uint8_t action)
{
    if (mode >= CONTROLLER_MODE_COUNT || button >= PAD_BUTTON_COUNT ||
        !action_exists((controller_mode_t)mode, action)) {
        return false;
    }
    map->actions[mode][button] = action;
    return true;
}

void button_map_repair(button_map_t *map)
{
    for (int mode = 0; mode < CONTROLLER_MODE_COUNT; mode++) {
        for (int button = 0; button < PAD_BUTTON_COUNT; button++) {
            if (!action_exists((controller_mode_t)mode, map->actions[mode][button])) {
                map->actions[mode][button] = k_defaults[mode][button];
            }
        }
    }
}

static wiimote_button_t classic_button(wii_action_t action)
{
    switch (action) {
    case ACTION_UP: return WIIMOTE_BUTTON_CLASSIC_UP;
    case ACTION_DOWN: return WIIMOTE_BUTTON_CLASSIC_DOWN;
    case ACTION_LEFT: return WIIMOTE_BUTTON_CLASSIC_LEFT;
    case ACTION_RIGHT: return WIIMOTE_BUTTON_CLASSIC_RIGHT;
    case ACTION_A: return WIIMOTE_BUTTON_CLASSIC_A;
    case ACTION_B: return WIIMOTE_BUTTON_CLASSIC_B;
    case ACTION_X: return WIIMOTE_BUTTON_CLASSIC_X;
    case ACTION_Y: return WIIMOTE_BUTTON_CLASSIC_Y;
    case ACTION_L: return WIIMOTE_BUTTON_CLASSIC_L;
    case ACTION_R: return WIIMOTE_BUTTON_CLASSIC_R;
    case ACTION_ZL: return WIIMOTE_BUTTON_CLASSIC_ZL;
    case ACTION_ZR: return WIIMOTE_BUTTON_CLASSIC_ZR;
    case ACTION_PLUS: return WIIMOTE_BUTTON_CLASSIC_PLUS;
    case ACTION_MINUS: return WIIMOTE_BUTTON_CLASSIC_MINUS;
    case ACTION_HOME: return WIIMOTE_BUTTON_CLASSIC_HOME;
    default: return NO_BUTTON;
    }
}

static wiimote_button_t remote_button(wii_action_t action, bool sideways)
{
    switch (action) {
    /* Held sideways, the remote's D-pad is turned a quarter: what the player
     * sees as up is the button marked right. */
    case ACTION_UP: return sideways ? WIIMOTE_BUTTON_RIGHT : WIIMOTE_BUTTON_UP;
    case ACTION_DOWN: return sideways ? WIIMOTE_BUTTON_LEFT : WIIMOTE_BUTTON_DOWN;
    case ACTION_LEFT: return sideways ? WIIMOTE_BUTTON_UP : WIIMOTE_BUTTON_LEFT;
    case ACTION_RIGHT: return sideways ? WIIMOTE_BUTTON_DOWN : WIIMOTE_BUTTON_RIGHT;
    case ACTION_A: return WIIMOTE_BUTTON_A;
    case ACTION_B: return WIIMOTE_BUTTON_B;
    case ACTION_ONE: return WIIMOTE_BUTTON_ONE;
    case ACTION_TWO: return WIIMOTE_BUTTON_TWO;
    case ACTION_PLUS: return WIIMOTE_BUTTON_PLUS;
    case ACTION_MINUS: return WIIMOTE_BUTTON_MINUS;
    case ACTION_HOME: return WIIMOTE_BUTTON_HOME;
    default: return NO_BUTTON;
    }
}

wiimote_button_t action_button(controller_mode_t mode, wii_action_t action)
{
    if (mode == CONTROLLER_MODE_CLASSIC) {
        return classic_button(action);
    }
    if (mode == CONTROLLER_MODE_NUNCHUK && action == ACTION_C) {
        return WIIMOTE_BUTTON_NUNCHUK_C;
    }
    if (mode == CONTROLLER_MODE_NUNCHUK && action == ACTION_Z) {
        return WIIMOTE_BUTTON_NUNCHUK_Z;
    }
    return remote_button(action, mode == CONTROLLER_MODE_REMOTE);
}

bool action_exists(controller_mode_t mode, uint8_t action)
{
    switch (action) {
    case ACTION_NONE:
        return true;
    case ACTION_SHAKE:
    case ACTION_CENTER_POINTER:
        return mode != CONTROLLER_MODE_CLASSIC;
    case ACTION_SHAKE_NUNCHUK:
    case ACTION_SWITCH_POINTER:
        return mode == CONTROLLER_MODE_NUNCHUK;
    case ACTION_TILT_SIDES:
    case ACTION_TILT_FRONT:
    case ACTION_TILT_LEFT:
    case ACTION_TILT_RIGHT:
        return mode == CONTROLLER_MODE_REMOTE;
    default:
        return action < ACTION_COUNT && action_button(mode, (wii_action_t)action) != NO_BUTTON;
    }
}

static float trigger_level(int32_t analog, bool pressed)
{
    /* Digital-only triggers (SN30 Pro) just set the button. */
    const float level = (float)analog / 1023.0f;
    return pressed || level > 1.0f ? 1.0f : (level < 0.0f ? 0.0f : level);
}

float pad_button_level(const uni_gamepad_t *gp, pad_button_t button)
{
    /* Bluepad32 names face buttons by position, Xbox style:
     * A = south, B = east, X = west, Y = north. */
    static const uint16_t k_buttons[PAD_BUTTON_COUNT] = {
        [PAD_SOUTH] = BUTTON_A, [PAD_EAST] = BUTTON_B, [PAD_WEST] = BUTTON_X, [PAD_NORTH] = BUTTON_Y,
        [PAD_L1] = BUTTON_SHOULDER_L, [PAD_R1] = BUTTON_SHOULDER_R,
        [PAD_L3] = BUTTON_THUMB_L, [PAD_R3] = BUTTON_THUMB_R,
    };
    switch (button) {
    case PAD_UP: return (gp->dpad & DPAD_UP) != 0;
    case PAD_DOWN: return (gp->dpad & DPAD_DOWN) != 0;
    case PAD_LEFT: return (gp->dpad & DPAD_LEFT) != 0;
    case PAD_RIGHT: return (gp->dpad & DPAD_RIGHT) != 0;
    case PAD_SELECT: return (gp->misc_buttons & MISC_BUTTON_SELECT) != 0;
    case PAD_START: return (gp->misc_buttons & MISC_BUTTON_START) != 0;
    case PAD_L2: return trigger_level(gp->brake, (gp->buttons & BUTTON_TRIGGER_L) != 0);
    case PAD_R2: return trigger_level(gp->throttle, (gp->buttons & BUTTON_TRIGGER_R) != 0);
    default: return (gp->buttons & k_buttons[button]) != 0;
    }
}
