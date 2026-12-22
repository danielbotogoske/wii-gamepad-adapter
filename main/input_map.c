/* SPDX-License-Identifier: MIT */
#include "input_map.h"

#include <math.h>
#include <string.h>

/* 1: the Wii's a/b/x/y follow the gamepad's labels instead of positions. */
#define ADAPTER_LABEL_LAYOUT 0

#define STICK_DEADZONE 0.08f
#define STICK_AS_DPAD_THRESHOLD 0.5f
#define TRIGGER_DIGITAL_THRESHOLD 0.85f

/* Accelerometer: 0 g = 0x200, 1 g = +0x6a (WiimoteAnything's calibration). */
#define ACCEL_ZERO 512.0f
#define ACCEL_ONE_G 106.0f
#define SHAKE_AMPLITUDE_G 2.5f
#define SHAKE_PERIOD_MS 160

/* Motion sensors. Raise the gains for an even lighter shake. */
#define SHAKE_GAIN 2.5f
#define SHAKE_DEADZONE_G 0.12f
#define SWING_GAIN_G 0.3f    /* g per rad/s of wrist movement */
#define SWING_DEADZONE 2.0f  /* rad/s: slower turns are just aiming */
/* To and fro within the window: a shake. It then lasts for the hold time. */
#define TWIST_THRESHOLD 2.5f /* rad/s */
#define PUSH_THRESHOLD_G 0.5f
#define SHAKE_WINDOW_S 0.3f
#define SHAKE_HOLD_S 0.3f
#define GRAVITY_SMOOTHING_S 0.4f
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

static void map_classic(const uni_gamepad_t *gp, wii_input_t *out)
{
    bool *b = out->buttons;
    float *a = out->axes;

    b[WIIMOTE_BUTTON_CLASSIC_UP] = (gp->dpad & DPAD_UP) != 0;
    b[WIIMOTE_BUTTON_CLASSIC_DOWN] = (gp->dpad & DPAD_DOWN) != 0;
    b[WIIMOTE_BUTTON_CLASSIC_LEFT] = (gp->dpad & DPAD_LEFT) != 0;
    b[WIIMOTE_BUTTON_CLASSIC_RIGHT] = (gp->dpad & DPAD_RIGHT) != 0;

    /* Bluepad32 names face buttons by position, Xbox style:
     * A = south, B = east, X = west, Y = north.
     * Classic Controller (Nintendo layout): a = east, b = south, x = north, y = west. */
#if ADAPTER_LABEL_LAYOUT
    b[WIIMOTE_BUTTON_CLASSIC_A] = (gp->buttons & BUTTON_A) != 0;
    b[WIIMOTE_BUTTON_CLASSIC_B] = (gp->buttons & BUTTON_B) != 0;
    b[WIIMOTE_BUTTON_CLASSIC_X] = (gp->buttons & BUTTON_X) != 0;
    b[WIIMOTE_BUTTON_CLASSIC_Y] = (gp->buttons & BUTTON_Y) != 0;
#else
    b[WIIMOTE_BUTTON_CLASSIC_A] = (gp->buttons & BUTTON_B) != 0;
    b[WIIMOTE_BUTTON_CLASSIC_B] = (gp->buttons & BUTTON_A) != 0;
    b[WIIMOTE_BUTTON_CLASSIC_X] = (gp->buttons & BUTTON_Y) != 0;
    b[WIIMOTE_BUTTON_CLASSIC_Y] = (gp->buttons & BUTTON_X) != 0;
#endif
    b[WIIMOTE_BUTTON_CLASSIC_PLUS] = (gp->misc_buttons & MISC_BUTTON_START) != 0;
    b[WIIMOTE_BUTTON_CLASSIC_MINUS] = (gp->misc_buttons & MISC_BUTTON_SELECT) != 0;
    b[WIIMOTE_BUTTON_CLASSIC_HOME] = (gp->misc_buttons & MISC_BUTTON_SYSTEM) != 0;

    /* Analog triggers (0..1023). Digital-only triggers (SN30 Pro) set the button. */
    float lt = clampf((float)gp->brake / 1023.0f, 0.0f, 1.0f);
    float rt = clampf((float)gp->throttle / 1023.0f, 0.0f, 1.0f);
    if (gp->buttons & BUTTON_TRIGGER_L) {
        lt = 1.0f;
    }
    if (gp->buttons & BUTTON_TRIGGER_R) {
        rt = 1.0f;
    }
    /* L/R are the analog triggers (with a click at the end of travel), ZL/ZR
     * the small inner buttons -> gamepad L1/R1. */
    b[WIIMOTE_BUTTON_CLASSIC_ZL] = (gp->buttons & BUTTON_SHOULDER_L) != 0;
    b[WIIMOTE_BUTTON_CLASSIC_ZR] = (gp->buttons & BUTTON_SHOULDER_R) != 0;
    b[WIIMOTE_BUTTON_CLASSIC_L] = lt >= TRIGGER_DIGITAL_THRESHOLD;
    b[WIIMOTE_BUTTON_CLASSIC_R] = rt >= TRIGGER_DIGITAL_THRESHOLD;
    a[WIIMOTE_AXIS_CLASSIC_LT] = lt;
    a[WIIMOTE_AXIS_CLASSIC_RT] = rt;
    stick(gp->axis_x, gp->axis_y, &a[WIIMOTE_AXIS_CLASSIC_LX], &a[WIIMOTE_AXIS_CLASSIC_LY]);
    stick(gp->axis_rx, gp->axis_ry, &a[WIIMOTE_AXIS_CLASSIC_RX], &a[WIIMOTE_AXIS_CLASSIC_RY]);
}

static void map_remote_sideways(const uni_gamepad_t *gp, wii_input_t *out)
{
    bool *b = out->buttons;
    float x, y;
    stick(gp->axis_x, gp->axis_y, &x, &y);

    /* Held sideways, the remote's D-pad is turned a quarter: what the player
     * sees as up is the button marked right. */
    b[WIIMOTE_BUTTON_RIGHT] = (gp->dpad & DPAD_UP) || y > STICK_AS_DPAD_THRESHOLD;
    b[WIIMOTE_BUTTON_LEFT] = (gp->dpad & DPAD_DOWN) || y < -STICK_AS_DPAD_THRESHOLD;
    b[WIIMOTE_BUTTON_UP] = (gp->dpad & DPAD_LEFT) || x < -STICK_AS_DPAD_THRESHOLD;
    b[WIIMOTE_BUTTON_DOWN] = (gp->dpad & DPAD_RIGHT) || x > STICK_AS_DPAD_THRESHOLD;

    b[WIIMOTE_BUTTON_ONE] = (gp->buttons & BUTTON_X) != 0;
    b[WIIMOTE_BUTTON_TWO] = (gp->buttons & BUTTON_A) != 0;
    b[WIIMOTE_BUTTON_A] = (gp->buttons & BUTTON_B) != 0;
    b[WIIMOTE_BUTTON_B] = (gp->buttons & (BUTTON_Y | BUTTON_TRIGGER_R)) != 0;
}

static void map_nunchuk(const uni_gamepad_t *gp, wii_input_t *out)
{
    bool *b = out->buttons;

    b[WIIMOTE_BUTTON_UP] = (gp->dpad & DPAD_UP) != 0;
    b[WIIMOTE_BUTTON_DOWN] = (gp->dpad & DPAD_DOWN) != 0;
    b[WIIMOTE_BUTTON_LEFT] = (gp->dpad & DPAD_LEFT) != 0;
    b[WIIMOTE_BUTTON_RIGHT] = (gp->dpad & DPAD_RIGHT) != 0;

    b[WIIMOTE_BUTTON_A] = (gp->buttons & BUTTON_A) != 0;
    b[WIIMOTE_BUTTON_B] = (gp->buttons & (BUTTON_B | BUTTON_TRIGGER_R)) != 0;
    b[WIIMOTE_BUTTON_ONE] = (gp->buttons & BUTTON_X) != 0;
    b[WIIMOTE_BUTTON_TWO] = (gp->buttons & BUTTON_Y) != 0;
    b[WIIMOTE_BUTTON_NUNCHUK_C] = (gp->buttons & BUTTON_SHOULDER_L) != 0;
    b[WIIMOTE_BUTTON_NUNCHUK_Z] = (gp->buttons & BUTTON_TRIGGER_L) != 0;
    stick(gp->axis_x, gp->axis_y, &out->axes[WIIMOTE_AXIS_NUNCHUK_X], &out->axes[WIIMOTE_AXIS_NUNCHUK_Y]);
}

void map_inputs(controller_mode_t mode, const uni_gamepad_t *gp, wii_input_t *out)
{
    memset(out, 0, sizeof(*out));
    /* HOME on the remote always works, even in screens that ignore the CC. */
    out->buttons[WIIMOTE_BUTTON_HOME] = (gp->misc_buttons & MISC_BUTTON_SYSTEM) != 0;

    if (mode == CONTROLLER_MODE_CLASSIC) {
        /* Nothing else on the remote: games that read both would add them up. */
        map_classic(gp, out);
        return;
    }
    out->buttons[WIIMOTE_BUTTON_PLUS] = (gp->misc_buttons & MISC_BUTTON_START) != 0;
    out->buttons[WIIMOTE_BUTTON_MINUS] = (gp->misc_buttons & MISC_BUTTON_SELECT) != 0;
    if (mode == CONTROLLER_MODE_NUNCHUK) {
        map_nunchuk(gp, out);
    } else {
        map_remote_sideways(gp, out);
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

bool motion_update(motion_t *motion, const uni_gamepad_t *gp, float dt_s)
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
    detect_shake(motion, turn, add(accel, scale(motion->gravity, -1.0f)), dt_s);
    return true;
}

pad_vector_t motion_accel(const motion_t *motion, const uni_gamepad_t *gp)
{
    const pad_vector_t push = add(accel_in_g(gp), scale(motion->gravity, -1.0f));
    /* Wrists turn a gamepad around its middle, where the sensor sits and feels
     * little. A remote is longer: give it what its far end would feel. Roll
     * is left out, since that is how sideways games steer; only a roll to
     * and fro counts, as a shake. */
    const pad_vector_t swing = {-motion->turn.y, motion->turn.x, 0.0f};
    const pad_vector_t shake = add(scale(beyond(push, SHAKE_DEADZONE_G), SHAKE_GAIN),
                                   scale(beyond(swing, SWING_DEADZONE), SWING_GAIN_G));
    return add(motion->gravity, shake);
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
