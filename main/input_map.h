/* SPDX-License-Identifier: MIT */
/*
 * Gamepad -> Wii input mapping, one table per controller mode. Pure functions
 * and plain state: no Bluetooth, no ESP-IDF, so tests/ runs them on a PC.
 */
#ifndef INPUT_MAP_H
#define INPUT_MAP_H

#include <stdbool.h>
#include <stdint.h>

#include "button_map.h"

/** Which tilt the Wii sees when the remote is held sideways. Stored in NVS and
 * known to web/index.html: do not renumber. */
typedef enum {
    TILT_AXIS_ALL = 0,
    TILT_AXIS_SIDES, /**< Left and right only. */
    TILT_AXIS_FRONT, /**< Forwards and backwards only. */
    TILT_AXIS_NONE, /**< Only the tilt buttons. */
    TILT_AXIS_COUNT
} tilt_axis_t;

/** What moves the pointer in Nunchuk mode. Stored in NVS: do not renumber. */
typedef enum {
    POINTER_SOURCE_BOTH = 0,
    POINTER_SOURCE_STICK,
    POINTER_SOURCE_GYRO,
    POINTER_SOURCE_COUNT
} pointer_source_t;

/** One value per stick, in percent of its full way. Stored in NVS as it is. */
typedef struct {
    uint8_t left, right;
} stick_percent_t;

typedef struct {
    bool buttons[WIIMOTE_BUTTON_COUNT];
    float axes[WIIMOTE_AXIS_COUNT];
    bool shake;
    bool shake_nunchuk;
    bool center_pointer;
    bool switch_pointer;
    float tilt; /**< Tilt buttons: 1 = all the way left, -1 = right. */
    tilt_axis_t held_tilt_axis; /**< Asked for by a held button; TILT_AXIS_ALL = none. */
} wii_input_t;

/** Wii Remote axes: +x left, +y towards the player, +z up. In g. */
typedef struct {
    float x, y, z;
} wii_accel_t;

/** Gamepad axes: +x right, +y up, +z towards the player. In g. */
typedef struct {
    float x, y, z;
} pad_vector_t;

/** One sensor axis swinging to and fro. */
typedef struct {
    int8_t direction;
    float since_s;
} swing_t;

#define MOTION_SWING_AXES 6 /* gyroscope and accelerometer */

/** Tells tilting from shaking. All zero = no sample yet. */
typedef struct {
    swing_t swings[MOTION_SWING_AXES];
    float shake_left_s;
    pad_vector_t gravity;
    pad_vector_t turn;      /**< Gyroscope without its bias, rad/s. */
    pad_vector_t bias;
    pad_vector_t rest_turn; /**< Slow average while looking for a rest. */
    float rest_s;
    float roll_step, pitch_step; /**< Tilt held in firm steps, rad. */
    float button_step;           /**< Where the tilt buttons want the remote, rad. */
    float button_roll;           /**< How far it got, rad. */
    bool settled;
    bool has_gyro;
} motion_t;

/** 10-bit raw accelerometer sample. */
typedef struct {
    int16_t x, y, z;
} wii_accel_raw_t;

typedef struct {
    int x, y;
    bool visible;
} ir_dot_t;

/** Pointer position on the screen (-1..1, +x right, +y up) and remote roll. */
typedef struct {
    float x, y;
    float roll;
    float pitch_trend, yaw_trend;     /**< Average gyroscope, rad/s. */
    float pending_pitch, pending_yaw; /**< Turned, but not shown yet, rad. */
} pointer_t;

wiimote_extension_t controller_mode_extension(controller_mode_t mode);
const char *controller_mode_name(controller_mode_t mode);

/** Share/Select + D-pad: left = remote, up = classic, right = nunchuk. */
bool mode_shortcut(const uni_gamepad_t *gp, controller_mode_t *out_mode);

/** Below 1 percent there is nothing left to ignore: a DualShock 4 has steps of 0.8. */
#define STICK_DEADZONE_MIN 1
#define STICK_DEADZONE_MAX 50
#define STICK_DEADZONE_DEFAULT 8

/** How far the sticks are from the center, rounded up: a deadzone of this much hides it. */
stick_percent_t sticks_deflection(const uni_gamepad_t *gp);
/** Centers a stick inside its deadzone. The rest of the way still reaches the edge. */
void sticks_apply_deadzones(uni_gamepad_t *gp, stick_percent_t deadzones);

/** Expects sticks that went through sticks_apply_deadzones(). */
void map_inputs(const button_map_t *map, controller_mode_t mode, const uni_gamepad_t *gp, wii_input_t *out);

/** Sideways, the tilt moves in steps of this many degrees; 0 = smoothly. */
#define TILT_STEP_DEFAULT 10
#define TILT_STEP_MAX 45
#define BUTTON_TILT_DEFAULT 45
#define BUTTON_TILT_MAX 90

/** Follows the gamepad's tilt with gyroscope and accelerometer. False when it has no sensors. */
bool motion_update(motion_t *motion, const uni_gamepad_t *gp, uint8_t tilt_step_deg, float dt_s);
/** Tilt buttons, in the same steps. The gamepad's own tilt comes on top. */
void motion_press_tilt(motion_t *motion, float level, uint8_t max_deg, uint8_t tilt_step_deg, float dt_s);
/** To-and-fro movement seen just now, wrist twists included. */
bool motion_is_shaking(const motion_t *motion);
/** Which way is up. With the Nunchuk small angles are toned down, to keep the
 * pointer on the screen. Sideways it moves in firm steps, so a trembling hand
 * does not flicker, and the axes left out stay level. */
pad_vector_t motion_tilt(const motion_t *motion, controller_mode_t mode, tilt_axis_t axis);
/** The tilt plus an amplified shake, so a small flick is enough. */
pad_vector_t motion_accel(const motion_t *motion, controller_mode_t mode, const uni_gamepad_t *gp, pad_vector_t tilt);
/** Turns a gamepad acceleration into the remote's axes for the way it is held. */
wii_accel_t map_accel(controller_mode_t mode, pad_vector_t accel);
/** One moment of a full shake gesture. Games compare reports, not times, so it
 * moves on with every report the console got. */
wii_accel_t add_shake(controller_mode_t mode, wii_accel_t accel, uint32_t report);
wii_accel_raw_t accel_to_raw(wii_accel_t accel);

void pointer_reset(pointer_t *pointer);
/** What the switch button changes to: the stick alone, or back to the gyroscope too. */
pointer_source_t pointer_source_switched(pointer_source_t source);
/** The source only matters in Nunchuk mode; sideways it is always the right stick. */
void pointer_update(pointer_t *pointer, controller_mode_t mode, pointer_source_t source, const uni_gamepad_t *gp,
                    const motion_t *motion, float dt_s);
/** The two ends of the sensor bar as the remote's camera sees them. */
void pointer_to_dots(const pointer_t *pointer, controller_mode_t mode, ir_dot_t dots[2]);

#endif
