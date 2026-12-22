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
#define GYRO_DEADZONE 0.02f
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

wii_accel_t map_accel(controller_mode_t mode, const uni_gamepad_t *gp)
{
    const wii_accel_t idle = {0.0f, 0.0f, 1.0f};
    /* Gamepad axes: +x right, +y up, +z towards the player. */
    const float right = gp->accel[0] / UNI_STANDARD_GRAVITY;
    const float up = gp->accel[1] / UNI_STANDARD_GRAVITY;
    const float back = gp->accel[2] / UNI_STANDARD_GRAVITY;
    const bool has_sensor = right != 0.0f || up != 0.0f || back != 0.0f;

    if (mode == CONTROLLER_MODE_CLASSIC || !has_sensor) {
        return idle;
    }
    if (mode == CONTROLLER_MODE_REMOTE) {
        /* Sideways: the remote's nose points to the player's left. */
        return (wii_accel_t){.x = back, .y = right, .z = up};
    }
    return (wii_accel_t){.x = -right, .y = back, .z = up};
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

static float gyro_rate(float rad_per_s)
{
    return fabsf(rad_per_s) < GYRO_DEADZONE ? 0.0f : rad_per_s;
}

static void update_roll(pointer_t *pointer, wii_accel_t accel, float dt_s)
{
    const float magnitude = sqrtf(accel.x * accel.x + accel.y * accel.y + accel.z * accel.z);
    const float across = sqrtf(accel.x * accel.x + accel.z * accel.z);
    /* Only gravity tells the roll: skip swings, and a remote pointing straight up or down. */
    if (magnitude < 0.7f || magnitude > 1.3f || across < 0.3f) {
        return;
    }
    float delta = atan2f(accel.x, accel.z) - pointer->roll;
    delta = remainderf(delta, 2.0f * (float)M_PI);
    pointer->roll += delta * clampf(dt_s / ROLL_SMOOTHING_S, 0.0f, 1.0f);
}

void pointer_update(pointer_t *pointer, controller_mode_t mode, const uni_gamepad_t *gp, wii_accel_t accel,
                    float dt_s)
{
    float x, y;
    stick(gp->axis_rx, gp->axis_ry, &x, &y);
    /* Squared response: precise near the center, fast at the edge. */
    pointer->x += x * fabsf(x) * POINTER_STICK_SPEED * dt_s;
    pointer->y += y * fabsf(y) * POINTER_STICK_SPEED * dt_s;

    if (mode == CONTROLLER_MODE_NUNCHUK) {
        /* Right-handed: +pitch is nose up, +yaw turns left. */
        pointer->y += gyro_rate(gp->gyro[0]) * dt_s / GYRO_HALF_SCREEN_PITCH;
        pointer->x -= gyro_rate(gp->gyro[1]) * dt_s / GYRO_HALF_SCREEN_YAW;
    }
    pointer->x = clampf(pointer->x, -POINTER_LIMIT, POINTER_LIMIT);
    pointer->y = clampf(pointer->y, -POINTER_LIMIT, POINTER_LIMIT);
    update_roll(pointer, accel, dt_s);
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
