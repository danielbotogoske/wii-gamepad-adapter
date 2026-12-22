/* SPDX-License-Identifier: MIT */
#include "input_map.h"

#include <math.h>
#include <string.h>

#define STICK_DEADZONE 0.08f
#define STICK_AS_DPAD_THRESHOLD 0.5f
#define PRESSED_THRESHOLD 0.85f

/* Accelerometer: 0 g = 0x200, 1 g = +0x6a (WiimoteAnything's calibration). */
#define ACCEL_ZERO 512.0f
#define ACCEL_ONE_G 106.0f
#define SHAKE_AMPLITUDE_G 2.5f
#define SHAKE_PERIOD_MS 160

/* Motion sensors. Raise the gains for an even lighter shake. */
#define SHAKE_GAIN 2.5f
#define SHAKE_DEADZONE_G 0.3f
#define SWING_GAIN_G 0.3f    /* g per rad/s of wrist movement */
#define SWING_DEADZONE 2.0f  /* rad/s: slower turns are just aiming */
/* To and fro within the window: a shake. It then lasts for the hold time. */
#define TWIST_THRESHOLD 2.5f /* rad/s */
#define PUSH_THRESHOLD_G 0.5f
#define SHAKE_WINDOW_S 0.3f
#define SHAKE_HOLD_S 0.3f
/* How far past the edge of a tilt step the hand must go, as a part of the step. */
#define TILT_MARGIN 0.3f
/* Long, so moving the gamepad about does not pass for a tilt. */
#define GRAVITY_SMOOTHING_S 1.0f
#define GRAVITY_SMOOTHING_NO_GYRO_S 0.08f
#define GRAVITY_TOLERANCE_G 0.3f
#define GRAVITY_MIN_TRUST 0.05f

/* Camera: 1024 x 768. Edge-to-edge pointing covers about 25 x 20 degrees. */
#define CAMERA_CENTER_X 512.0f
#define CAMERA_CENTER_Y 384.0f
#define CAMERA_MAX_X 1023
#define CAMERA_MAX_Y 767
#define POINTER_RANGE_X 305.0f
#define POINTER_RANGE_Y 245.0f
#define POINTER_LIMIT 1.2f
#define SENSOR_BAR_HALF_WIDTH 65.0f
#define POINTER_STICK_SPEED 1.8f
/* Turning the gamepad this far (radians) moves the pointer half a screen. */
#define GYRO_HALF_SCREEN_YAW 0.22f
#define GYRO_HALF_SCREEN_PITCH 0.175f
/* Below this speed (rad/s) movement fades out instead of stopping dead. */
#define GYRO_FADE 0.03f
/* Slow aiming is smoothed against tremor; from this speed on nothing is delayed. */
#define GYRO_SMOOTHING_S 0.04f
#define GYRO_DIRECT_SPEED 0.4f
/* Lets a gamepad that is not held level turn the pointer at full speed. */
#define YAW_RELAX 1.41f
/* A gamepad lying still shows the gyroscope's own error. */
#define REST_TOLERANCE 0.015f
#define REST_MAX_BIAS 0.12f
#define REST_AFTER_S 1.0f
#define REST_SMOOTHING_S 0.5f
#define ROLL_SMOOTHING_S 0.1f

static float clampf(float value, float lo, float hi)
{
    return value < lo ? lo : (value > hi ? hi : value);
}

static void stick(int32_t raw_x, int32_t raw_y, float *out_x, float *out_y)
{
    /* Bluepad32: -512..511, +y is down. Wii: -1..1, +y is up. */
    float x = (float)raw_x / 512.0f;
    float y = -(float)raw_y / 512.0f;
    float mag = sqrtf(x * x + y * y);
    if (mag < STICK_DEADZONE) {
        *out_x = 0.0f;
        *out_y = 0.0f;
        return;
    }
    /* Radial deadzone, rescaled so the edge still reaches full deflection. */
    float scale = (mag - STICK_DEADZONE) / (1.0f - STICK_DEADZONE) / mag;
    if (mag * scale > 1.0f) {
        scale = 1.0f / mag;
    }
    *out_x = x * scale;
    *out_y = y * scale;
}

wiimote_extension_t controller_mode_extension(controller_mode_t mode)
{
    switch (mode) {
    case CONTROLLER_MODE_CLASSIC:
        return WIIMOTE_EXT_CLASSIC;
    case CONTROLLER_MODE_NUNCHUK:
        return WIIMOTE_EXT_NUNCHUK;
    default:
        return WIIMOTE_EXT_NONE;
    }
}

const char *controller_mode_name(controller_mode_t mode)
{
    switch (mode) {
    case CONTROLLER_MODE_REMOTE:
        return "Wii Remote (sideways)";
    case CONTROLLER_MODE_CLASSIC:
        return "Wii Remote + Classic Controller";
    case CONTROLLER_MODE_NUNCHUK:
        return "Wii Remote + Nunchuk";
    default:
        return "?";
    }
}

bool mode_shortcut(const uni_gamepad_t *gp, controller_mode_t *out_mode)
{
    if ((gp->misc_buttons & (MISC_BUTTON_SELECT | MISC_BUTTON_START)) != MISC_BUTTON_SELECT) {
        return false;
    }
    switch (gp->dpad) {
    case DPAD_LEFT:
        *out_mode = CONTROLLER_MODE_REMOTE;
        return true;
    case DPAD_UP:
        *out_mode = CONTROLLER_MODE_CLASSIC;
        return true;
    case DPAD_RIGHT:
        *out_mode = CONTROLLER_MODE_NUNCHUK;
        return true;
    default:
        return false;
    }
}

static void apply_action(controller_mode_t mode, wii_action_t action, float level, wii_input_t *out)
{
    const bool pressed = level >= PRESSED_THRESHOLD;
    const wiimote_button_t button = action_button(mode, action);

    if (button < WIIMOTE_BUTTON_COUNT) {
        out->buttons[button] |= pressed;
    }
    /* The Classic Controller's L and R also tell how far they are pressed. */
    if (button == WIIMOTE_BUTTON_CLASSIC_L) {
        out->axes[WIIMOTE_AXIS_CLASSIC_LT] = fmaxf(out->axes[WIIMOTE_AXIS_CLASSIC_LT], level);
    } else if (button == WIIMOTE_BUTTON_CLASSIC_R) {
        out->axes[WIIMOTE_AXIS_CLASSIC_RT] = fmaxf(out->axes[WIIMOTE_AXIS_CLASSIC_RT], level);
    }
    out->shake |= pressed && action == ACTION_SHAKE;
    out->shake_nunchuk |= pressed && action == ACTION_SHAKE_NUNCHUK;
    out->center_pointer |= pressed && action == ACTION_CENTER_POINTER;
    if (pressed && action == ACTION_TILT_SIDES) {
        out->held_tilt_axis = TILT_AXIS_SIDES;
    } else if (pressed && action == ACTION_TILT_FRONT) {
        out->held_tilt_axis = TILT_AXIS_FRONT;
    }
}

static void map_sticks(controller_mode_t mode, const uni_gamepad_t *gp, wii_input_t *out)
{
    float x, y;
    stick(gp->axis_x, gp->axis_y, &x, &y);

    switch (mode) {
    case CONTROLLER_MODE_CLASSIC:
        out->axes[WIIMOTE_AXIS_CLASSIC_LX] = x;
        out->axes[WIIMOTE_AXIS_CLASSIC_LY] = y;
        stick(gp->axis_rx, gp->axis_ry, &out->axes[WIIMOTE_AXIS_CLASSIC_RX], &out->axes[WIIMOTE_AXIS_CLASSIC_RY]);
        break;
    case CONTROLLER_MODE_NUNCHUK:
        out->axes[WIIMOTE_AXIS_NUNCHUK_X] = x;
        out->axes[WIIMOTE_AXIS_NUNCHUK_Y] = y;
        break;
    default:
        out->buttons[action_button(mode, ACTION_UP)] |= y > STICK_AS_DPAD_THRESHOLD;
        out->buttons[action_button(mode, ACTION_DOWN)] |= y < -STICK_AS_DPAD_THRESHOLD;
        out->buttons[action_button(mode, ACTION_LEFT)] |= x < -STICK_AS_DPAD_THRESHOLD;
        out->buttons[action_button(mode, ACTION_RIGHT)] |= x > STICK_AS_DPAD_THRESHOLD;
        break;
    }
}

void map_inputs(const button_map_t *map, controller_mode_t mode, const uni_gamepad_t *gp, wii_input_t *out)
{
    memset(out, 0, sizeof(*out));
    for (int button = 0; button < PAD_BUTTON_COUNT; button++) {
        const float level = pad_button_level(gp, (pad_button_t)button);
        apply_action(mode, (wii_action_t)map->actions[mode][button], level, out);
    }
    map_sticks(mode, gp, out);
    if (gp->misc_buttons & MISC_BUTTON_SYSTEM) {
        /* HOME on the remote always works, even in screens that ignore the CC. */
        out->buttons[WIIMOTE_BUTTON_HOME] = true;
        if (mode == CONTROLLER_MODE_CLASSIC) {
            out->buttons[WIIMOTE_BUTTON_CLASSIC_HOME] = true;
        }
    }
}

static float length(pad_vector_t v)
{
    return sqrtf(v.x * v.x + v.y * v.y + v.z * v.z);
}

static pad_vector_t scale(pad_vector_t v, float factor)
{
    return (pad_vector_t){v.x * factor, v.y * factor, v.z * factor};
}

static pad_vector_t add(pad_vector_t a, pad_vector_t b)
{
    return (pad_vector_t){a.x + b.x, a.y + b.y, a.z + b.z};
}

/* Drops the first `deadzone` of the length, so nothing jumps at its edge. */
static pad_vector_t beyond(pad_vector_t v, float deadzone)
{
    const float size = length(v);
    return size <= deadzone ? (pad_vector_t){0} : scale(v, (size - deadzone) / size);
}

static pad_vector_t accel_in_g(const uni_gamepad_t *gp)
{
    const pad_vector_t accel = {gp->accel[0], gp->accel[1], gp->accel[2]};
    return scale(accel, 1.0f / UNI_STANDARD_GRAVITY);
}

/* True when the axis swings back shortly after swinging the other way. */
static bool swing_reversed(swing_t *swing, float value, float threshold, float dt_s)
{
    swing->since_s += dt_s;
    if (fabsf(value) < threshold) {
        return false;
    }
    const int8_t direction = value > 0.0f ? 1 : -1;
    const bool reversed = swing->direction == -direction && swing->since_s <= SHAKE_WINDOW_S;
    swing->direction = direction;
    swing->since_s = 0.0f;
    return reversed;
}

static void detect_shake(motion_t *motion, pad_vector_t turn, pad_vector_t push, float dt_s)
{
    const float twists[] = {turn.x, turn.y, turn.z};
    const float pushes[] = {push.x, push.y, push.z};
    bool reversed = false;
    for (int i = 0; i < 3; i++) {
        reversed |= swing_reversed(&motion->swings[i], twists[i], TWIST_THRESHOLD, dt_s);
        reversed |= swing_reversed(&motion->swings[i + 3], pushes[i], PUSH_THRESHOLD_G, dt_s);
    }
    motion->shake_left_s = reversed ? SHAKE_HOLD_S : fmaxf(motion->shake_left_s - dt_s, 0.0f);
}

static float hold_step(float held, float angle, float step)
{
    if (step <= 0.0f) {
        return angle;
    }
    const float off = remainderf(angle - held, 2.0f * (float)M_PI);
    /* The step may have been changed since. */
    const float held_step = roundf(held / step) * step;
    return fabsf(off) <= step * (0.5f + TILT_MARGIN) ? held_step : roundf(angle / step) * step;
}

static void update_steps(motion_t *motion, uint8_t step_deg)
{
    const pad_vector_t g = motion->gravity;
    const float step = (float)step_deg * (float)M_PI / 180.0f;
    const float upright = hypotf(g.y, g.z);
    motion->roll_step = hold_step(motion->roll_step, atan2f(g.x, upright), step);
    /* Standing on its side, the gamepad has no pitch. */
    if (upright > 0.2f) {
        motion->pitch_step = hold_step(motion->pitch_step, atan2f(g.z, g.y), step);
    }
}

pad_vector_t motion_tilt(const motion_t *motion, controller_mode_t mode, tilt_axis_t axis)
{
    if (mode != CONTROLLER_MODE_REMOTE) {
        return motion->gravity;
    }
    const float roll = axis == TILT_AXIS_FRONT ? 0.0f : motion->roll_step;
    const float pitch = axis == TILT_AXIS_SIDES ? 0.0f : motion->pitch_step;
    const float upright = cosf(roll);
    return (pad_vector_t){sinf(roll), upright * cosf(pitch), upright * sinf(pitch)};
}

bool motion_is_shaking(const motion_t *motion)
{
    return motion->shake_left_s > 0.0f;
}

static void learn_bias(motion_t *motion, pad_vector_t raw_turn, float dt_s)
{
    const pad_vector_t off = add(raw_turn, scale(motion->rest_turn, -1.0f));
    const float weight = clampf(dt_s / REST_SMOOTHING_S, 0.0f, 1.0f);
    if (length(off) > REST_TOLERANCE || length(raw_turn) > REST_MAX_BIAS) {
        motion->rest_turn = raw_turn;
        motion->rest_s = 0.0f;
        return;
    }
    motion->rest_turn = add(motion->rest_turn, scale(off, weight));
    motion->rest_s += dt_s;
    if (motion->rest_s >= REST_AFTER_S) {
        const pad_vector_t error = add(motion->rest_turn, scale(motion->bias, -1.0f));
        motion->bias = add(motion->bias, scale(error, weight));
    }
}

bool motion_update(motion_t *motion, const uni_gamepad_t *gp, uint8_t tilt_step_deg, float dt_s)
{
    const pad_vector_t accel = accel_in_g(gp);
    const float size = length(accel);
    if (size == 0.0f) {
        *motion = (motion_t){.bias = motion->bias};
        return false;
    }
    if (!motion->settled) {
        motion->gravity = scale(accel, 1.0f / size);
        motion->settled = true;
    }
    const pad_vector_t raw_turn = {gp->gyro[0], gp->gyro[1], gp->gyro[2]};
    if (length(raw_turn) > 0.0f) {
        motion->has_gyro = true;
        learn_bias(motion, raw_turn, dt_s);
    }
    const pad_vector_t turn = motion->has_gyro ? add(raw_turn, scale(motion->bias, -1.0f)) : raw_turn;
    motion->turn = turn;
    /* Turning the gamepad turns gravity the other way: the gyroscope follows
     * a tilt at once and does not feel shakes. */
    const pad_vector_t g = motion->gravity;
    const pad_vector_t rotated = {
        g.x - (turn.y * g.z - turn.z * g.y) * dt_s,
        g.y - (turn.z * g.x - turn.x * g.z) * dt_s,
        g.z - (turn.x * g.y - turn.y * g.x) * dt_s,
    };
    /* The accelerometer removes the drift, mostly while it reads plain gravity. */
    const float trust = clampf(1.0f - fabsf(size - 1.0f) / GRAVITY_TOLERANCE_G, GRAVITY_MIN_TRUST, 1.0f);
    const float smoothing_s = motion->has_gyro ? GRAVITY_SMOOTHING_S : GRAVITY_SMOOTHING_NO_GYRO_S;
    const float weight = clampf(trust * dt_s / smoothing_s, 0.0f, 1.0f);
    const pad_vector_t blended = add(scale(rotated, 1.0f - weight), scale(accel, weight / size));
    const float blended_size = length(blended);
    if (blended_size > 0.1f) {
        motion->gravity = scale(blended, 1.0f / blended_size);
    }
    update_steps(motion, tilt_step_deg);
    detect_shake(motion, turn, add(accel, scale(motion->gravity, -1.0f)), dt_s);
    return true;
}

pad_vector_t motion_accel(const motion_t *motion, const uni_gamepad_t *gp, pad_vector_t tilt)
{
    const pad_vector_t push = add(accel_in_g(gp), scale(motion->gravity, -1.0f));
    /* Wrists turn a gamepad around its middle, where the sensor sits and feels
     * little. A remote is longer: give it what its far end would feel. Roll
     * is left out, since that is how sideways games steer; only a roll to
     * and fro counts, as a shake. */
    const pad_vector_t swing = {-motion->turn.y, motion->turn.x, 0.0f};
    const pad_vector_t shake = add(scale(beyond(push, SHAKE_DEADZONE_G), SHAKE_GAIN),
                                   scale(beyond(swing, SWING_DEADZONE), SWING_GAIN_G));
    return add(tilt, shake);
}

wii_accel_t map_accel(controller_mode_t mode, pad_vector_t accel)
{
    switch (mode) {
    case CONTROLLER_MODE_REMOTE:
        /* Sideways: the remote's nose points to the player's left. */
        return (wii_accel_t){.x = accel.z, .y = accel.x, .z = accel.y};
    case CONTROLLER_MODE_NUNCHUK:
        return (wii_accel_t){.x = -accel.x, .y = accel.z, .z = accel.y};
    default:
        return (wii_accel_t){0.0f, 0.0f, 1.0f};
    }
}

float shake_offset_g(int64_t now_ms)
{
    const float phase = (float)(now_ms % SHAKE_PERIOD_MS) / (float)SHAKE_PERIOD_MS;
    return SHAKE_AMPLITUDE_G * sinf(2.0f * (float)M_PI * phase);
}

static int16_t g_to_raw(float g)
{
    return (int16_t)lroundf(clampf(ACCEL_ZERO + g * ACCEL_ONE_G, 0.0f, 1023.0f));
}

wii_accel_raw_t accel_to_raw(wii_accel_t accel)
{
    return (wii_accel_raw_t){g_to_raw(accel.x), g_to_raw(accel.y), g_to_raw(accel.z)};
}

void pointer_reset(pointer_t *pointer)
{
    memset(pointer, 0, sizeof(*pointer));
}

/* Turning left or right as seen in the room: gravity tells which way is up,
 * however far the gamepad leans back. */
static float yaw_rate(const motion_t *motion)
{
    const float world = motion->turn.y * motion->gravity.y + motion->turn.z * motion->gravity.z;
    const float local = sqrtf(motion->turn.y * motion->turn.y + motion->turn.z * motion->turn.z);
    return copysignf(fminf(fabsf(world) * YAW_RELAX, local), world);
}

static void update_aim(pointer_t *pointer, const motion_t *motion, float dt_s)
{
    /* Right-handed: +pitch is nose up, +yaw turns left. */
    const float pitch = motion->turn.x;
    const float yaw = yaw_rate(motion);
    const float speed = sqrtf(pitch * pitch + yaw * yaw);
    const float smoothing_s = GYRO_SMOOTHING_S * clampf(1.0f - speed / GYRO_DIRECT_SPEED, 0.0f, 1.0f);
    const float weight = dt_s > 0.0f ? dt_s / (dt_s + smoothing_s) : 0.0f;
    pointer->pitch_rate += (pitch - pointer->pitch_rate) * weight;
    pointer->yaw_rate += (yaw - pointer->yaw_rate) * weight;

    const float smooth_speed = hypotf(pointer->pitch_rate, pointer->yaw_rate);
    const float fade = clampf(smooth_speed / GYRO_FADE, 0.0f, 1.0f);
    pointer->y += pointer->pitch_rate * fade * dt_s / GYRO_HALF_SCREEN_PITCH;
    pointer->x -= pointer->yaw_rate * fade * dt_s / GYRO_HALF_SCREEN_YAW;
}

static void update_roll(pointer_t *pointer, wii_accel_t tilt, float dt_s)
{
    const float across = sqrtf(tilt.x * tilt.x + tilt.z * tilt.z);
    /* A remote pointing straight up or down has no roll. */
    if (across < 0.3f) {
        return;
    }
    float delta = atan2f(tilt.x, tilt.z) - pointer->roll;
    delta = remainderf(delta, 2.0f * (float)M_PI);
    pointer->roll += delta * clampf(dt_s / ROLL_SMOOTHING_S, 0.0f, 1.0f);
}

void pointer_update(pointer_t *pointer, controller_mode_t mode, const uni_gamepad_t *gp,
                    const motion_t *motion, float dt_s)
{
    float x, y;
    stick(gp->axis_rx, gp->axis_ry, &x, &y);
    /* Squared response: precise near the center, fast at the edge. */
    pointer->x += x * fabsf(x) * POINTER_STICK_SPEED * dt_s;
    pointer->y += y * fabsf(y) * POINTER_STICK_SPEED * dt_s;

    if (mode == CONTROLLER_MODE_NUNCHUK) {
        update_aim(pointer, motion, dt_s);
    }
    pointer->x = clampf(pointer->x, -POINTER_LIMIT, POINTER_LIMIT);
    pointer->y = clampf(pointer->y, -POINTER_LIMIT, POINTER_LIMIT);
    if (motion->settled) {
        update_roll(pointer, map_accel(mode, motion->gravity), dt_s);
    }
}

void pointer_to_dots(const pointer_t *pointer, controller_mode_t mode, ir_dot_t dots[2])
{
    const float c = cosf(pointer->roll);
    const float s = sinf(pointer->roll);
    /* Pointing right moves the bar to the camera's left; pointing up moves it down. */
    const float center_x = -pointer->x * POINTER_RANGE_X;
    const float center_y = -pointer->y * POINTER_RANGE_Y;

    for (int i = 0; i < 2; i++) {
        const float x = center_x + (i == 0 ? -SENSOR_BAR_HALF_WIDTH : SENSOR_BAR_HALF_WIDTH);
        const float y = center_y;
        dots[i].x = (int)lroundf(CAMERA_CENTER_X + x * c - y * s);
        dots[i].y = (int)lroundf(CAMERA_CENTER_Y + x * s + y * c);
        /* The Wii Menu gives the cursor to the Classic Controller only while
         * the remote does not see the sensor bar. */
        dots[i].visible = mode != CONTROLLER_MODE_CLASSIC && dots[i].x >= 0 && dots[i].x <= CAMERA_MAX_X &&
                          dots[i].y >= 0 && dots[i].y <= CAMERA_MAX_Y;
    }
}
