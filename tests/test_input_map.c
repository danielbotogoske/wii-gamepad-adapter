/* SPDX-License-Identifier: MIT */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "adapter_status.h"
#include "input_map.h"
#include "light_color.h"
#include "profile.h"
#include "wiimote_proto.h"

static int g_fails;
#define CHECK(c)                                          \
    do {                                                  \
        if (!(c)) {                                       \
            printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); \
            g_fails++;                                    \
        }                                                 \
    } while (0)
#define NEAR(a, b) (fabsf((a) - (b)) < 0.01f)

static const float G = UNI_STANDARD_GRAVITY;

static button_map_t k_map;
static uint8_t s_step_deg = 5;

static int pressed_count(const wii_input_t *in)
{
    int n = 0;
    for (int i = 0; i < WIIMOTE_BUTTON_COUNT; i++) {
        n += in->buttons[i];
    }
    return n;
}

static void test_classic_does_not_mirror(void)
{
    uni_gamepad_t gp = {.dpad = DPAD_UP, .buttons = BUTTON_A, .misc_buttons = MISC_BUTTON_START};
    wii_input_t in;
    map_inputs(&k_map, CONTROLLER_MODE_CLASSIC, &gp, &in);
    CHECK(in.buttons[WIIMOTE_BUTTON_CLASSIC_UP] && in.buttons[WIIMOTE_BUTTON_CLASSIC_B] &&
          in.buttons[WIIMOTE_BUTTON_CLASSIC_PLUS]);
    CHECK(pressed_count(&in) == 3);
}

static void test_sideways_dpad(void)
{
    const struct {
        uint8_t dpad;
        int x, y;
        wiimote_button_t expected;
    } cases[] = {
        {DPAD_UP, 0, -511, WIIMOTE_BUTTON_RIGHT},
        {DPAD_DOWN, 0, 511, WIIMOTE_BUTTON_LEFT},
        {DPAD_LEFT, -511, 0, WIIMOTE_BUTTON_UP},
        {DPAD_RIGHT, 511, 0, WIIMOTE_BUTTON_DOWN},
    };
    for (size_t i = 0; i < 4; i++) {
        wii_input_t in;
        uni_gamepad_t dpad = {.dpad = cases[i].dpad};
        uni_gamepad_t stick = {.axis_x = cases[i].x, .axis_y = cases[i].y};
        map_inputs(&k_map, CONTROLLER_MODE_REMOTE, &dpad, &in);
        CHECK(in.buttons[cases[i].expected] && pressed_count(&in) == 1);
        map_inputs(&k_map, CONTROLLER_MODE_REMOTE, &stick, &in);
        CHECK(in.buttons[cases[i].expected] && pressed_count(&in) == 1);
    }
}

static void test_nunchuk(void)
{
    uni_gamepad_t gp = {.buttons = BUTTON_TRIGGER_L | BUTTON_SHOULDER_L | BUTTON_A, .axis_y = -512};
    wii_input_t in;
    map_inputs(&k_map, CONTROLLER_MODE_NUNCHUK, &gp, &in);
    CHECK(in.buttons[WIIMOTE_BUTTON_NUNCHUK_Z] && in.buttons[WIIMOTE_BUTTON_NUNCHUK_C] &&
          in.buttons[WIIMOTE_BUTTON_A] && pressed_count(&in) == 3);
    CHECK(NEAR(in.axes[WIIMOTE_AXIS_NUNCHUK_Y], 1.0f));
}

static void test_stick_deadzones(void)
{
    const uni_gamepad_t resting = {.axis_x = 30, .axis_y = -30, .axis_rx = 30}; /* 8.3 and 5.9 percent */
    CHECK(sticks_deflection(&resting).left == 9 && sticks_deflection(&resting).right == 6);

    uni_gamepad_t gp = resting;
    sticks_apply_deadzones(&gp, sticks_deflection(&resting));
    CHECK(gp.axis_x == 0 && gp.axis_y == 0 && gp.axis_rx == 0);

    gp = resting;
    sticks_apply_deadzones(&gp, (stick_percent_t){.left = 9, .right = 1});
    CHECK(gp.axis_x == 0 && gp.axis_rx > 20 && gp.axis_rx < 30); /* each stick has its own */

    /* Nothing jumps at the border, the edge stays in reach, the direction stays. */
    gp = (uni_gamepad_t){.axis_x = 155, .axis_rx = -512, .axis_ry = 0};
    sticks_apply_deadzones(&gp, (stick_percent_t){.left = 30, .right = 50});
    CHECK(gp.axis_x >= 0 && gp.axis_x < 5 && gp.axis_rx == -512);
    gp = (uni_gamepad_t){.axis_x = 300, .axis_y = 150};
    sticks_apply_deadzones(&gp, (stick_percent_t){.left = 20, .right = 20});
    CHECK(abs(gp.axis_x - 2 * gp.axis_y) <= 1 && gp.axis_x < 300);

    wii_input_t in;
    gp = (uni_gamepad_t){.axis_x = 511, .axis_y = -511};
    sticks_apply_deadzones(&gp, (stick_percent_t){.left = 8, .right = 8});
    map_inputs(&k_map, CONTROLLER_MODE_NUNCHUK, &gp, &in);
    CHECK(NEAR(hypotf(in.axes[WIIMOTE_AXIS_NUNCHUK_X], in.axes[WIIMOTE_AXIS_NUNCHUK_Y]), 1.0f));
}

static void test_brightness(void)
{
    const light_color_t color = {255, 100, 0};
    const light_color_t full = light_color_dimmed(color, 100);
    const light_color_t half = light_color_dimmed(color, 50);
    const light_color_t least = light_color_dimmed(color, 1);
    const light_color_t off = light_color_dimmed(color, 0);
    CHECK(full.red == 255 && full.green == 100 && full.blue == 0);
    CHECK(half.red == 64 && half.green == 25 && half.blue == 0);
    CHECK(least.red == 1 && least.blue == 0);
    CHECK(off.red == 0 && off.green == 0 && off.blue == 0);
}

static void test_shortcut(void)
{
    controller_mode_t mode = CONTROLLER_MODE_COUNT;
    uni_gamepad_t gp = {.misc_buttons = MISC_BUTTON_SELECT, .dpad = DPAD_RIGHT};
    CHECK(mode_shortcut(&gp, &mode) && mode == CONTROLLER_MODE_NUNCHUK);
    gp.dpad = DPAD_LEFT;
    CHECK(mode_shortcut(&gp, &mode) && mode == CONTROLLER_MODE_REMOTE);
    gp.dpad = DPAD_UP;
    CHECK(mode_shortcut(&gp, &mode) && mode == CONTROLLER_MODE_CLASSIC);
    gp.dpad = 0;
    CHECK(!mode_shortcut(&gp, &mode));
    gp.dpad = DPAD_UP;
    gp.misc_buttons = MISC_BUTTON_SELECT | MISC_BUTTON_START; /* sync combo */
    CHECK(!mode_shortcut(&gp, &mode));
}

static wii_accel_t sense(controller_mode_t mode, motion_t *motion, const uni_gamepad_t *gp)
{
    return motion_update(motion, gp, s_step_deg, 0.005f) ? map_accel(mode, motion_accel(motion, mode, gp, motion_tilt(motion, mode, TILT_AXIS_ALL))) : (wii_accel_t){0, 0, 1};
}

static void test_accel(void)
{
    uni_gamepad_t none = {0};
    uni_gamepad_t flat = {.accel = {0, G, 0}};
    uni_gamepad_t right_down = {.accel = {-G, 0, 0}};
    motion_t m = {0};
    wii_accel_raw_t raw = accel_to_raw(sense(CONTROLLER_MODE_NUNCHUK, &m, &none));
    CHECK(raw.x == 0x200 && raw.y == 0x200 && raw.z == 0x26a);
    raw = accel_to_raw(sense(CONTROLLER_MODE_REMOTE, &m, &flat));
    CHECK(raw.x == 0x200 && raw.y == 0x200 && raw.z == 0x26a);
    /* Remote's left side up: +x. */
    m = (motion_t){0};
    CHECK(NEAR(sense(CONTROLLER_MODE_NUNCHUK, &m, &right_down).x, 1.0f));
    /* Sideways, steering right lifts the nose (+y is the tail): -y. */
    CHECK(NEAR(sense(CONTROLLER_MODE_REMOTE, &m, &right_down).y, -1.0f));
    CHECK(NEAR(sense(CONTROLLER_MODE_CLASSIC, &m, &right_down).z, 1.0f));
}

/* Rolling to 45 degrees at any speed must read as that tilt, not as a shake. */
static void test_tilt(bool with_gyro, float turn_s, float tolerance)
{
    const float target = (float)M_PI / 4.0f;
    const float rate = target / turn_s;
    motion_t m = {0};
    float worst = 0.0f;
    for (float t = 0.0f; t < turn_s + 0.5f; t += 0.005f) {
        const float angle = t < turn_s ? rate * t : target;
        const float expected = -sinf(angle);
        uni_gamepad_t gp = {.accel = {-G * sinf(angle), G * cosf(angle), 0}};
        /* Right side down is a clockwise roll: negative around +z. */
        gp.gyro[2] = with_gyro && t > 0.0f && t < turn_s ? -rate : 0.0f;
        CHECK(motion_update(&m, &gp, s_step_deg, 0.005f));
        worst = fmaxf(worst, fabsf(m.gravity.x - expected));
    }
    if (worst > tolerance) {
        printf("tilt in %.2f s, gyro %d: off by %.3f g\n", (double)turn_s, with_gyro, (double)worst);
    }
    CHECK(worst <= tolerance);
    CHECK(!motion_is_shaking(&m));
}

static void test_hand_tremor_is_quiet(void)
{
    motion_t m = {0};
    for (int i = 0; i < 400; i++) {
        const float wobble = 0.08f * sinf((float)i * 0.3f);
        uni_gamepad_t gp = {.accel = {G * wobble, G, 0}, .gyro = {0.01f, 0, 0}};
        CHECK(fabsf(sense(CONTROLLER_MODE_REMOTE, &m, &gp).y) < 0.03f);
    }
}

/* Trembling by 1.5 degrees around any angle, step edges included: at most one change. */
static void test_tilt_does_not_flicker(uint8_t step_deg, float tremor_deg)
{
    s_step_deg = step_deg;
    const float degree = (float)M_PI / 180.0f;
    for (float center = -60.0f; center <= 60.0f; center += 0.5f) {
        motion_t m = {0};
        int changes = 0;
        int16_t before = 0;
        for (int i = 0; i < 600; i++) {
            const float turn = 2.0f * (float)M_PI * 6.0f;
            const float t = (float)i * 0.005f;
            const float roll = (center + tremor_deg * sinf(turn * t)) * degree;
            uni_gamepad_t gp = {.accel = {-G * sinf(roll), G * cosf(roll), 0},
                                .gyro = {0, 0, -tremor_deg * degree * turn * cosf(turn * t)}};
            const int16_t y = accel_to_raw(sense(CONTROLLER_MODE_REMOTE, &m, &gp)).y;
            changes += i > 0 && y != before;
            before = y;
        }
        CHECK(changes <= (step_deg > 0 ? 1 : 2));
        const float shown = asinf(((float)before - 512.0f) / 106.0f) / degree;
        CHECK(fabsf(shown + center) < 0.8f * (float)step_deg + tremor_deg + 0.7f);
    }
    s_step_deg = 5;
}

/* Slowly tilting from side to side walks through every step, each one distinct. */
static void test_tilt_steps(uint8_t step_deg, int expected)
{
    s_step_deg = step_deg;
    motion_t m = {0};
    int steps = 0;
    int16_t before = -1;
    for (int i = 0; i <= 1200; i++) {
        const float roll = (-60.0f + 0.1f * (float)i) * (float)M_PI / 180.0f;
        uni_gamepad_t gp = {.accel = {-G * sinf(roll), G * cosf(roll), 0}, .gyro = {0, 0, -0.349f}};
        const int16_t y = accel_to_raw(sense(CONTROLLER_MODE_REMOTE, &m, &gp)).y;
        CHECK(before < 0 || y <= before);
        steps += y != before;
        before = y;
    }
    CHECK(abs(steps - expected) <= 1);
    s_step_deg = 5;
}

/* From the panel, mid-game: the next sample is on the new grid. 0 is smooth. */
static void test_changing_the_step(void)
{
    const float degree = (float)M_PI / 180.0f;
    uni_gamepad_t gp = {.accel = {-G * sinf(17.0f * degree), G * cosf(17.0f * degree), 0}};
    motion_t m = {0};
    motion_update(&m, &gp, 5, 0.005f);
    CHECK(NEAR(m.roll_step / degree, -15.0f));
    motion_update(&m, &gp, 20, 0.005f);
    CHECK(NEAR(m.roll_step / degree, -20.0f));
    motion_update(&m, &gp, 0, 0.005f);
    CHECK(fabsf(m.roll_step / degree + 17.0f) < 1.6f);
}

/* Without steps the tilt keeps up with the hand, yet a tremor stays invisible. */
static void test_smooth_tilt(void)
{
    const float degree = (float)M_PI / 180.0f;
    motion_t m = {0};
    for (int i = 0; i <= 600; i++) {
        const float roll = (-60.0f + 0.2f * (float)i) * degree;
        const uni_gamepad_t gp = {.accel = {G * sinf(roll), G * cosf(roll), 0}, .gyro = {0, 0, 40.0f * degree}};
        motion_update(&m, &gp, 0, 0.005f);
        CHECK(fabsf(m.roll_step - roll) < 2.5f * degree);
    }
}

/* One axis: moving the other one, or pushing the gamepad about, changes nothing. */
static void test_single_tilt_axis(void)
{
    const float degree = (float)M_PI / 180.0f;
    motion_t m = {0};
    for (int pitch = -60; pitch <= 60; pitch += 5) {
        const float roll = 30.0f * degree, lean = (float)pitch * degree;
        const uni_gamepad_t gp = {.accel = {G * sinf(roll), G * cosf(roll) * cosf(lean), G * cosf(roll) * sinf(lean)}};
        m = (motion_t){0};
        motion_update(&m, &gp, 10, 0.005f);
        const pad_vector_t sides = motion_tilt(&m, CONTROLLER_MODE_REMOTE, TILT_AXIS_SIDES);
        CHECK(NEAR(sides.x, 0.5f) && NEAR(sides.y, 0.866f) && sides.z == 0.0f);
        const pad_vector_t front = motion_tilt(&m, CONTROLLER_MODE_REMOTE, TILT_AXIS_FRONT);
        CHECK(front.x == 0.0f && NEAR(hypotf(front.y, front.z), 1.0f));
        /* Halfway between two steps either is fine. */
        CHECK(pitch % 10 != 0 || NEAR(front.z, sinf(lean)));
    }
    /* Other modes keep the plain tilt. */
    CHECK(motion_tilt(&m, CONTROLLER_MODE_CLASSIC, TILT_AXIS_SIDES).z == m.gravity.z);

    /* A sideways push of 0.4 g for 0.2 s must not turn into a step. */
    const uni_gamepad_t still = {.accel = {0, G, 0}, .gyro = {0.001f, 0, 0}};
    const uni_gamepad_t pushed = {.accel = {0.4f * G, G, 0}, .gyro = {0.001f, 0, 0}};
    m = (motion_t){0};
    for (int i = 0; i < 100; i++) {
        motion_update(&m, i >= 40 && i < 80 ? &pushed : &still, 10, 0.005f);
        CHECK(motion_tilt(&m, CONTROLLER_MODE_REMOTE, TILT_AXIS_SIDES).x == 0.0f);
    }
}

static float pressed_roll_deg(motion_t *m, float level, uint8_t step_deg, tilt_axis_t axis)
{
    for (int i = 0; i < 200; i++) {
        motion_press_tilt(m, level, 45, step_deg, 0.005f);
    }
    const pad_vector_t tilt = motion_tilt(m, CONTROLLER_MODE_REMOTE, axis);
    return atan2f(tilt.x, tilt.y) * 180.0f / (float)M_PI;
}

static void test_tilt_buttons(void)
{
    button_map_t map;
    wii_input_t in;
    button_map_reset_all(&map);
    CHECK(!button_map_set(&map, CONTROLLER_MODE_NUNCHUK, PAD_L2, ACTION_TILT_LEFT));
    CHECK(button_map_set(&map, CONTROLLER_MODE_REMOTE, PAD_L2, ACTION_TILT_LEFT));
    CHECK(button_map_set(&map, CONTROLLER_MODE_REMOTE, PAD_R2, ACTION_TILT_RIGHT));
    const uni_gamepad_t half_right = {.throttle = 512};
    map_inputs(&map, CONTROLLER_MODE_REMOTE, &half_right, &in);
    CHECK(NEAR(in.tilt, -0.5f) && pressed_count(&in) == 0);

    /* Left leans like steering left: the right side of the gamepad goes up. */
    motion_t m = {0};
    CHECK(NEAR(pressed_roll_deg(&m, 1.0f, 10, TILT_AXIS_ALL), 45.0f));
    CHECK(NEAR(pressed_roll_deg(&m, 0.5f, 10, TILT_AXIS_ALL), 20.0f));
    CHECK(NEAR(pressed_roll_deg(&m, 0.0f, 10, TILT_AXIS_ALL), 0.0f));
    CHECK(NEAR(pressed_roll_deg(&m, -1.0f, 0, TILT_AXIS_ALL), -45.0f));

    /* The gamepad's own tilt adds up, unless only the buttons count. */
    m.roll_step = 0.1745f;
    CHECK(NEAR(pressed_roll_deg(&m, 1.0f, 10, TILT_AXIS_ALL), 55.0f));
    CHECK(NEAR(pressed_roll_deg(&m, 1.0f, 10, TILT_AXIS_NONE), 45.0f));

    /* It gets there quickly, but does not jump. */
    m = (motion_t){0};
    motion_press_tilt(&m, 1.0f, 45, 10, 0.005f);
    CHECK(m.button_roll > 0.0f && m.button_roll < 0.05f);
}

/* Games drop the pointer from 45 degrees of lean on. */
static void test_pointing_tilt(void)
{
    const float degree = (float)M_PI / 180.0f;
    float before = -2.0f;
    for (int lean = -90; lean <= 90; lean++) {
        const motion_t m = {.gravity = {0, cosf((float)lean * degree), sinf((float)lean * degree)}, .settled = true};
        const pad_vector_t tilt = motion_tilt(&m, CONTROLLER_MODE_NUNCHUK, TILT_AXIS_ALL);
        const float shown = asinf(fmaxf(fminf(tilt.z, 1.0f), -1.0f)) / degree;
        CHECK(tilt.z > before);
        before = tilt.z;
        CHECK(abs(lean) > 50 || fabsf(shown) < 26.0f);
        CHECK(abs(lean) < 70 || fabsf(shown - (float)lean) < 0.1f);
    }
    /* A crooked grip is level, a real roll is not, and nothing jumps. */
    before = -181.0f;
    for (int roll = -179; roll <= 179; roll++) {
        const motion_t m = {.gravity = {sinf((float)roll * degree), cosf((float)roll * degree), 0}, .settled = true};
        const pad_vector_t tilt = motion_tilt(&m, CONTROLLER_MODE_NUNCHUK, TILT_AXIS_ALL);
        const float shown = atan2f(tilt.x, tilt.y) / degree;
        CHECK(shown >= before && (roll == -179 || shown - before < 1.5f));
        CHECK((abs(roll) <= 4) == (shown == 0.0f));
        CHECK(abs(roll) < 15 || fabsf(shown - (float)roll) < 0.1f);
        before = shown;
    }
}

/* A shake keeps the direction, which tells games how the remote is held. */
static void test_shake_keeps_pointing(void)
{
    const wii_accel_t held = {0.1f, 0.3f, 0.9f};
    float weakest = 9.0f, strongest = 0.0f;
    for (int ms = 0; ms < 240; ms++) {
        const wii_accel_t a = add_shake(CONTROLLER_MODE_NUNCHUK, held, ms);
        const float strength = a.z / held.z;
        CHECK(NEAR(a.x, held.x * strength) && NEAR(a.y, held.y * strength));
        weakest = fminf(weakest, strength);
        strongest = fmaxf(strongest, strength);
    }
    CHECK(weakest >= 0.99f && strongest > 3.3f);

    /* The pointer waits, and moves on afterwards. */
    const uni_gamepad_t none = {0};
    motion_t m = {.gravity = {0, 1, 0}, .turn = {1.0f, -1.0f, 0}, .settled = true, .shake_left_s = 0.2f};
    pointer_t p;
    pointer_reset(&p);
    pointer_update(&p, CONTROLLER_MODE_NUNCHUK, POINTER_SOURCE_BOTH, &none, &m, 0.1f);
    CHECK(p.x == 0.0f && p.y == 0.0f);
    m.shake_left_s = 0.0f;
    for (int i = 0; i < 25; i++) {
        pointer_update(&p, CONTROLLER_MODE_NUNCHUK, POINTER_SOURCE_BOTH, &none, &m, 0.004f);
    }
    CHECK(p.x > 0.2f && p.y > 0.2f);
}

/* 0.4 degrees of tremor stay below 2 % of the screen; aiming keeps its full way. */
static void test_tremor_does_not_move_the_pointer(void)
{
    const uni_gamepad_t none = {0};
    motion_t m = {.gravity = {0, 1, 0}, .settled = true};
    pointer_t p;
    float lowest = 0.0f, highest = 0.0f;
    pointer_reset(&p);
    for (int i = 0; i < 1000; i++) {
        const float turn = 2.0f * (float)M_PI * 8.0f;
        m.turn.y = 0.007f * turn * cosf(turn * (float)i * 0.004f);
        pointer_update(&p, CONTROLLER_MODE_NUNCHUK, POINTER_SOURCE_BOTH, &none, &m, 0.004f);
        if (i > 250) {
            lowest = fminf(lowest, p.x);
            highest = fmaxf(highest, p.x);
        }
    }
    CHECK(highest - lowest < 0.04f);

    pointer_reset(&p);
    for (int i = 0; i < 250; i++) {
        m.turn.y = i < 50 ? -0.8f : 0.0f; /* 0.16 rad */
        pointer_update(&p, CONTROLLER_MODE_NUNCHUK, POINTER_SOURCE_BOTH, &none, &m, 0.004f);
    }
    CHECK(fabsf(p.x - 0.16f / 0.22f) < 0.03f);
}

static void test_held_tilt_button(void)
{
    button_map_t map;
    wii_input_t in;
    const uni_gamepad_t l1 = {.buttons = BUTTON_SHOULDER_L};
    const uni_gamepad_t none = {0};
    button_map_reset_all(&map);
    CHECK(button_map_set(&map, CONTROLLER_MODE_REMOTE, PAD_L1, ACTION_TILT_SIDES));
    CHECK(!button_map_set(&map, CONTROLLER_MODE_NUNCHUK, PAD_L1, ACTION_TILT_SIDES));
    map_inputs(&map, CONTROLLER_MODE_REMOTE, &l1, &in);
    CHECK(in.held_tilt_axis == TILT_AXIS_SIDES && pressed_count(&in) == 0);
    map_inputs(&map, CONTROLLER_MODE_REMOTE, &none, &in);
    CHECK(in.held_tilt_axis == TILT_AXIS_ALL);
}

/* Peak distance from 1 g, and what is left of the tilt afterwards. */
static void test_light_shakes(void)
{
    motion_t m = {0};
    float push_peak = 0.0f, wrist_peak = 0.0f;
    for (int i = 0; i < 200; i++) {
        const float wave = sinf(2.0f * (float)M_PI * 5.0f * (float)i * 0.005f);
        uni_gamepad_t gp = {.accel = {0, G * (1.0f + 0.8f * wave), 0}};
        push_peak = fmaxf(push_peak, sense(CONTROLLER_MODE_REMOTE, &m, &gp).z - 1.0f);
    }
    CHECK(push_peak > 1.1f);
    CHECK(motion_is_shaking(&m)); /* and the full gesture takes over */
    CHECK(m.gravity.y > 0.99f);
    m = (motion_t){0};
    for (int i = 0; i < 200; i++) {
        const float t = (float)i * 0.005f;
        const float turn = 2.0f * (float)M_PI * 5.0f;
        const float pitch = 0.2f * sinf(turn * t);
        uni_gamepad_t gp = {.accel = {0, G * cosf(pitch), -G * sinf(pitch)}, .gyro = {0.2f * turn * cosf(turn * t), 0, 0}};
        wrist_peak = fmaxf(wrist_peak, fabsf(sense(CONTROLLER_MODE_REMOTE, &m, &gp).z - 1.0f));
    }
    CHECK(wrist_peak > 1.0f);
}

/* One-handed wrist twist: only the roll moves. */
static void test_wrist_twist(float hz, float swing_rad, bool expect_shake)
{
    motion_t m = {0};
    const float turn = 2.0f * (float)M_PI * hz;
    bool shaken = false;
    float worst_tilt = 0.0f;
    for (int i = 0; i < 400; i++) {
        const float t = (float)i * 0.005f;
        const float roll = swing_rad * sinf(turn * t);
        uni_gamepad_t gp = {.accel = {G * sinf(roll), G * cosf(roll), 0}, .gyro = {0, 0, swing_rad * turn * cosf(turn * t)}};
        CHECK(motion_update(&m, &gp, s_step_deg, 0.005f));
        shaken |= motion_is_shaking(&m);
        worst_tilt = fmaxf(worst_tilt, fabsf(m.gravity.x - sinf(roll)));
        if (i > 100) {
            CHECK(motion_is_shaking(&m) == expect_shake);
        }
    }
    CHECK(shaken == expect_shake);
    CHECK(worst_tilt < 0.1f);
    /* Holding still ends it. */
    uni_gamepad_t still = {.accel = {0, G, 0}};
    for (int i = 0; i < 80; i++) {
        motion_update(&m, &still, s_step_deg, 0.005f);
    }
    CHECK(!motion_is_shaking(&m));
}

static void test_pointer(void)
{
    uni_gamepad_t none = {0};
    /* Turn right (-yaw) and up (+pitch). */
    const motion_t turning = {.gravity = {0, 1, 0}, .turn = {1.0f, -1.0f, 0}, .settled = true};
    const motion_t still = {.gravity = {0, 1, 0}, .settled = true};
    pointer_t p;
    ir_dot_t dots[2];
    pointer_reset(&p);
    pointer_to_dots(&p, CONTROLLER_MODE_NUNCHUK, dots);
    CHECK(dots[0].visible && dots[1].visible && dots[0].x + dots[1].x == 1024 && dots[0].y == 384);
    pointer_to_dots(&p, CONTROLLER_MODE_CLASSIC, dots);
    CHECK(!dots[0].visible && !dots[1].visible);

    /* The bar goes left and down in the camera. */
    pointer_update(&p, CONTROLLER_MODE_NUNCHUK, POINTER_SOURCE_BOTH, &none, &turning, 0.1f);
    CHECK(p.x > 0.3f && p.y > 0.3f);
    pointer_to_dots(&p, CONTROLLER_MODE_NUNCHUK, dots);
    CHECK(dots[0].x + dots[1].x < 1024 && dots[0].y < 384);

    pointer_reset(&p);
    pointer_update(&p, CONTROLLER_MODE_REMOTE, POINTER_SOURCE_BOTH, &none, &turning, 0.1f);
    CHECK(p.x == 0 && p.y == 0); /* no gyro pointing sideways */

    uni_gamepad_t stick = {.axis_rx = 511, .axis_ry = -511};
    for (int i = 0; i < 500; i++) {
        pointer_update(&p, CONTROLLER_MODE_REMOTE, POINTER_SOURCE_BOTH, &stick, &still, 0.02f);
    }
    CHECK(p.x > 1.0f && p.x < 1.3f && p.y > 1.0f);
    pointer_to_dots(&p, CONTROLLER_MODE_REMOTE, dots);
    CHECK(dots[0].visible && dots[1].visible);
}

static void test_trembling_roll_keeps_the_cursor_still(void)
{
    const uni_gamepad_t none = {0};
    pointer_t p;
    ir_dot_t before[2], after[2];
    pointer_reset(&p);
    p.x = 0.8f;
    for (int i = 0; i < 2000; i++) {
        /* Around 20 degrees, where the roll is passed on in full. */
        const float roll = 0.35f + 0.025f * sinf((float)i * 0.3f);
        const motion_t m = {.gravity = {sinf(roll), cosf(roll), 0}, .settled = true};
        pointer_update(&p, CONTROLLER_MODE_NUNCHUK, POINTER_SOURCE_STICK, &none, &m, 0.005f);
        if (i == 1000) {
            pointer_to_dots(&p, CONTROLLER_MODE_NUNCHUK, before);
        }
    }
    pointer_to_dots(&p, CONTROLLER_MODE_NUNCHUK, after);
    CHECK(memcmp(before, after, sizeof(before)) == 0);
    CHECK(fabsf(fabsf(p.roll) - 0.35f) < 0.04f);
}

static void test_pointer_source(void)
{
    const uni_gamepad_t stick = {.axis_rx = 511};
    const motion_t turning_up = {.gravity = {0, 1, 0}, .turn = {1.0f, 0, 0}, .settled = true};
    pointer_t p;
    pointer_reset(&p);
    pointer_update(&p, CONTROLLER_MODE_NUNCHUK, POINTER_SOURCE_STICK, &stick, &turning_up, 0.1f);
    CHECK(p.x > 0.1f && p.y == 0);
    pointer_reset(&p);
    pointer_update(&p, CONTROLLER_MODE_NUNCHUK, POINTER_SOURCE_GYRO, &stick, &turning_up, 0.1f);
    CHECK(p.x == 0 && p.y > 0.1f);
    pointer_reset(&p);
    pointer_update(&p, CONTROLLER_MODE_REMOTE, POINTER_SOURCE_GYRO, &stick, &turning_up, 0.1f);
    CHECK(p.x > 0.1f && p.y == 0); /* sideways there is only the stick */

    CHECK(pointer_source_switched(POINTER_SOURCE_BOTH) == POINTER_SOURCE_STICK);
    CHECK(pointer_source_switched(POINTER_SOURCE_GYRO) == POINTER_SOURCE_STICK);
    CHECK(pointer_source_switched(POINTER_SOURCE_STICK) == POINTER_SOURCE_BOTH);

    button_map_t map;
    wii_input_t in;
    const uni_gamepad_t l3 = {.buttons = BUTTON_THUMB_L};
    button_map_reset_all(&map);
    CHECK(!button_map_set(&map, CONTROLLER_MODE_REMOTE, PAD_L3, ACTION_SWITCH_POINTER));
    CHECK(button_map_set(&map, CONTROLLER_MODE_NUNCHUK, PAD_L3, ACTION_SWITCH_POINTER));
    map_inputs(&map, CONTROLLER_MODE_NUNCHUK, &l3, &in);
    CHECK(in.switch_pointer && pressed_count(&in) == 0);
}

/* Leaning the gamepad back must not slow down turning left and right. */
static void test_leaning_back(void)
{
    const float lean = 0.7f;
    const motion_t m = {.gravity = {0, cosf(lean), -sinf(lean)}, .settled = true,
                        .turn = {0, -cosf(lean), sinf(lean)}};
    const uni_gamepad_t none = {0};
    pointer_t p;
    pointer_reset(&p);
    pointer_update(&p, CONTROLLER_MODE_NUNCHUK, POINTER_SOURCE_BOTH, &none, &m, 0.1f);
    CHECK(NEAR(p.x, 0.1f / 0.22f) && NEAR(p.y, 0.0f));
}

/* A crawl still moves the pointer, and a biased gyroscope at rest stops moving it. */
static void test_slow_aim_and_bias(void)
{
    const uni_gamepad_t none = {0};
    const motion_t crawl = {.gravity = {0, 1, 0}, .turn = {0, -0.015f, 0}, .settled = true};
    pointer_t p;
    pointer_reset(&p);
    for (int i = 0; i < 200; i++) {
        pointer_update(&p, CONTROLLER_MODE_NUNCHUK, POINTER_SOURCE_BOTH, &none, &crawl, 0.005f);
    }
    CHECK(p.x > 0.02f);

    motion_t m = {0};
    uni_gamepad_t rest = {.accel = {0, G, 0}, .gyro = {0.03f, -0.05f, 0.01f}};
    for (int i = 0; i < 1000; i++) {
        motion_update(&m, &rest, s_step_deg, 0.004f);
    }
    CHECK(fabsf(m.turn.x) < 0.001f && fabsf(m.turn.y) < 0.001f);
    pointer_reset(&p);
    for (int i = 0; i < 2500; i++) {
        motion_update(&m, &rest, s_step_deg, 0.004f);
        pointer_update(&p, CONTROLLER_MODE_NUNCHUK, POINTER_SOURCE_BOTH, &none, &m, 0.004f);
    }
    CHECK(fabsf(p.x) < 0.005f && fabsf(p.y) < 0.005f);
}

/* A button goes out at once; everything else keeps a steady 100 per second. */
static void test_report_timing(void)
{
    const uint8_t continuous[] = {0x12, 0x04, 0x31};
    wiimote_proto_t proto;
    uint8_t pkt[32];
    int sent = 0;
    wiimote_proto_init(&proto, WIIMOTE_EXT_NONE, 0xc0);
    proto.link_up = true;
    wiimote_proto_handle_output(&proto, continuous, sizeof(continuous));
    CHECK(wiimote_proto_poll(&proto, pkt, sizeof(pkt), 1000) > 0);
    CHECK(wiimote_proto_poll(&proto, pkt, sizeof(pkt), 1001) == 0);
    wiimote_proto_set_button(&proto, WIIMOTE_BUTTON_A, true);
    CHECK(wiimote_proto_poll(&proto, pkt, sizeof(pkt), 1002) > 0 && (pkt[3] & 0x08) != 0);
    wiimote_proto_set_button(&proto, WIIMOTE_BUTTON_A, true);
    CHECK(wiimote_proto_poll(&proto, pkt, sizeof(pkt), 1003) == 0);
    /* Polled every 4 ms, which does not divide the 5 ms period. */
    for (uint32_t t = 2000; t < 3000; t += 4) {
        sent += wiimote_proto_poll(&proto, pkt, sizeof(pkt), t) > 0;
    }
    CHECK(sent >= 198 && sent <= 202);
}

static void test_remapping(void)
{
    button_map_t map;
    wii_input_t in;
    const uni_gamepad_t r1 = {.buttons = BUTTON_SHOULDER_R};
    const uni_gamepad_t half_l2 = {.brake = 512};
    button_map_reset_all(&map);
    CHECK(button_map_set(&map, CONTROLLER_MODE_REMOTE, PAD_R1, ACTION_TWO));
    map_inputs(&map, CONTROLLER_MODE_REMOTE, &r1, &in);
    CHECK(in.buttons[WIIMOTE_BUTTON_TWO] && !in.shake && pressed_count(&in) == 1);
    /* Other modes keep theirs. */
    map_inputs(&map, CONTROLLER_MODE_NUNCHUK, &r1, &in);
    CHECK(in.shake && pressed_count(&in) == 0);
    /* The analog value follows the trigger, not the action. */
    CHECK(button_map_set(&map, CONTROLLER_MODE_CLASSIC, PAD_L2, ACTION_R));
    map_inputs(&map, CONTROLLER_MODE_CLASSIC, &half_l2, &in);
    CHECK(NEAR(in.axes[WIIMOTE_AXIS_CLASSIC_RT], 0.5f) && in.axes[WIIMOTE_AXIS_CLASSIC_LT] == 0.0f);
    CHECK(pressed_count(&in) == 0);
    CHECK(button_map_set(&map, CONTROLLER_MODE_REMOTE, PAD_R1, ACTION_NONE));
    map_inputs(&map, CONTROLLER_MODE_REMOTE, &r1, &in);
    CHECK(pressed_count(&in) == 0 && !in.shake);

    CHECK(!button_map_set(&map, CONTROLLER_MODE_REMOTE, PAD_R1, ACTION_C));
    CHECK(!button_map_set(&map, CONTROLLER_MODE_CLASSIC, PAD_R1, ACTION_SHAKE));
    CHECK(!button_map_set(&map, CONTROLLER_MODE_COUNT, PAD_R1, ACTION_A));
    CHECK(!button_map_set(&map, CONTROLLER_MODE_REMOTE, PAD_BUTTON_COUNT, ACTION_A));
    CHECK(!button_map_set(&map, CONTROLLER_MODE_REMOTE, PAD_R1, 200));
    map.actions[CONTROLLER_MODE_REMOTE][PAD_R1] = 200;
    map.actions[CONTROLLER_MODE_REMOTE][PAD_L1] = ACTION_A;
    button_map_repair(&map);
    CHECK(map.actions[CONTROLLER_MODE_REMOTE][PAD_R1] == ACTION_SHAKE);
    CHECK(map.actions[CONTROLLER_MODE_REMOTE][PAD_L1] == ACTION_A);
    button_map_reset(&map, CONTROLLER_MODE_REMOTE);
    CHECK(map.actions[CONTROLLER_MODE_REMOTE][PAD_L1] == ACTION_NONE);
    CHECK(map.actions[CONTROLLER_MODE_CLASSIC][PAD_L2] == ACTION_R);
}

static void test_profiles(void)
{
    profile_t profile;
    profile_list_t list = {0};
    const uint8_t longest[PROFILE_NAME_SIZE + 1] = "Monster Hunter Tri+";
    _Static_assert(sizeof(profile_t) == PROFILE_NAME_SIZE + 5 + sizeof(stick_percent_t) + sizeof(button_map_t), "stored without padding");
    profile_reset(&profile);
    CHECK(strcmp(profile.name, PROFILE_DEFAULT_NAME) == 0 && profile.tilt_step_deg == TILT_STEP_DEFAULT);
    CHECK(profile_set_name(&profile, longest, PROFILE_NAME_SIZE));
    CHECK(memcmp(profile.name, "Monster Hunter Tri", PROFILE_NAME_SIZE) == 0);
    CHECK(!profile_set_name(&profile, longest, PROFILE_NAME_SIZE + 1) && !profile_set_name(&profile, longest, 0));
    CHECK(profile_set_name(&profile, (const uint8_t *)"Wario", 5) && strcmp(profile.name, "Wario") == 0);

    profile.mode = 9;
    profile.tilt_axis = 9;
    profile.pointer_source = 9;
    profile.stick_deadzones = (stick_percent_t){.left = 0, .right = 51};
    profile.button_tilt_deg = 0; /* as in profiles of older firmware */
    profile.tilt_step_deg = 200;
    profile.buttons.actions[0][0] = 200;
    profile_repair(&profile);
    CHECK(profile.mode == PROFILE_DEFAULT_MODE && profile.tilt_axis == TILT_AXIS_ALL);
    CHECK(profile.pointer_source == POINTER_SOURCE_BOTH && profile.button_tilt_deg == BUTTON_TILT_DEFAULT);
    CHECK(profile.stick_deadzones.left == STICK_DEADZONE_DEFAULT);
    CHECK(profile.stick_deadzones.right == STICK_DEADZONE_DEFAULT);
    CHECK(profile.tilt_step_deg == TILT_STEP_DEFAULT && profile.buttons.actions[0][0] == ACTION_UP);
    CHECK(strcmp(profile.name, "Wario") == 0);

    CHECK(profile_free_slot(&list) == 1 && !profile_exists(&list, 1) && !profile_exists(&list, PROFILE_COUNT));
    for (int slot = 0; slot < PROFILE_COUNT; slot++) {
        list.names[slot][0] = 'a';
    }
    CHECK(profile_free_slot(&list) == PROFILE_COUNT);
    list.names[3][0] = '\0';
    CHECK(profile_free_slot(&list) == 3 && profile_exists(&list, 4));
}

static bool saw_status(wiimote_proto_t *proto, bool plugged)
{
    uint8_t pkt[32];
    int n = wiimote_proto_poll(proto, pkt, sizeof(pkt), 1000);
    return n == 8 && pkt[1] == 0x20 && ((pkt[4] & 0x02) != 0) == plugged;
}

/* What the console sees when the adapter unplugs and plugs the next extension. */
static void test_swap_is_announced(void)
{
    const uint8_t classic_id[6] = {0x00, 0x00, 0xa4, 0x20, 0x01, 0x01};
    const uint8_t nunchuk_id[6] = {0x00, 0x00, 0xa4, 0x20, 0x00, 0x00};
    wiimote_proto_t proto;
    uint8_t id[6], error;
    wiimote_proto_init(&proto, controller_mode_extension(CONTROLLER_MODE_CLASSIC), 0xc0);
    proto.link_up = true;
    CHECK(wiimote_ext_read(&proto.ext, 0xa400fa, id, 6, &error) == 0 && memcmp(id, classic_id, 6) == 0);
    wiimote_proto_set_extension(&proto, WIIMOTE_EXT_NONE);
    CHECK(saw_status(&proto, false));
    CHECK(wiimote_ext_read(&proto.ext, 0xa400fa, id, 6, &error) != 0);
    wiimote_proto_set_extension(&proto, controller_mode_extension(CONTROLLER_MODE_NUNCHUK));
    CHECK(saw_status(&proto, true));
    CHECK(wiimote_ext_read(&proto.ext, 0xa400fa, id, 6, &error) == 0 && memcmp(id, nunchuk_id, 6) == 0);
}

static void test_status(void)
{
    const uint8_t expected[ADAPTER_STATUS_SIZE] = {1, 2, 0x0b, 75, 1, 0x15, 0x04, 0x03, 0x02, 0x01, 2, 0, 0, 1, 100, 0,
                                                   62, 100, 12, 0xff};
    adapter_status_t a = {.mode = CONTROLLER_MODE_NUNCHUK, .gamepad_connected = true, .wii_connected = true,
                          .battery_percent = 75, .player_leds = 1,
                          .pointer_source = POINTER_SOURCE_STICK, .wii_disconnect_reason = 0x15,
                          .uptime_s = 0x01020304, .wii_drops = 2, .gamepad_drops = 256, .free_heap_kb = 100,
                          .gamepad_rate_hz = 248, .wii_rate_hz = 100, .button_delay_us = 1234,
                          .button_delay_max_us = ADAPTER_DELAY_UNKNOWN};
    adapter_status_t b = a;
    uint8_t packed[ADAPTER_STATUS_SIZE];
    adapter_status_pack(&a, packed);
    CHECK(memcmp(packed, expected, sizeof(packed)) == 0);
    b.uptime_s++;
    b.wii_rate_hz++;
    CHECK(!adapter_status_differs(&a, &b));
    b.syncing = true;
    CHECK(adapter_status_differs(&a, &b));

    const wii_pauses_t pauses = {.count = 0x0102, .longest_ms = 21, .largest_completion = 8};
    const uint8_t expected_pauses[ADAPTER_PAUSES_SIZE] = {2, 1, 21, 8};
    uint8_t packed_pauses[ADAPTER_PAUSES_SIZE];
    wii_pauses_pack(&pauses, packed_pauses);
    CHECK(memcmp(packed_pauses, expected_pauses, sizeof(packed_pauses)) == 0);
}

int main(void)
{
    button_map_reset_all(&k_map);
    test_remapping();
    test_classic_does_not_mirror();
    test_sideways_dpad();
    test_nunchuk();
    test_stick_deadzones();
    test_brightness();
    test_shortcut();
    test_accel();
    test_tilt(true, 1.0f, 0.03f);
    test_tilt(true, 0.2f, 0.05f);
    test_tilt(false, 1.0f, 0.15f);
    test_hand_tremor_is_quiet();
    test_tilt_does_not_flicker(0, 0.7f);
    test_tilt_does_not_flicker(5, 1.4f);
    test_tilt_does_not_flicker(10, 2.8f);
    test_tilt_does_not_flicker(20, 5.5f);
    test_tilt_steps(5, 24);
    test_tilt_steps(10, 12);
    test_tilt_steps(20, 6);
    test_changing_the_step();
    test_smooth_tilt();
    test_single_tilt_axis();
    test_held_tilt_button();
    test_tilt_buttons();
    test_pointing_tilt();
    test_shake_keeps_pointing();
    test_tremor_does_not_move_the_pointer();
    test_light_shakes();
    test_wrist_twist(3.0f, 0.35f, true);  /* the shake that games missed */
    test_wrist_twist(4.0f, 0.15f, true);  /* a light one */
    test_wrist_twist(0.7f, 0.5f, false);  /* steering left and right */
    test_pointer();
    test_pointer_source();
    test_trembling_roll_keeps_the_cursor_still();
    test_leaning_back();
    test_slow_aim_and_bias();
    test_report_timing();
    test_swap_is_announced();
    test_status();
    test_profiles();
    printf(g_fails ? "%d checks failed\n" : "all input map tests passed\n", g_fails);
    return g_fails != 0;
}
