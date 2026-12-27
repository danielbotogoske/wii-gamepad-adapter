/* SPDX-License-Identifier: MIT */
#include <assert.h>
#include <stdio.h>

#include "announcer.h"

static announcer_t s_announcer;
static announcer_input_t s_input;

static void start(void)
{
    s_announcer = (announcer_t)ANNOUNCER_INIT;
    s_input = (announcer_input_t){.can_speak = true};
}

static voice_clip_t at(int64_t now_ms)
{
    return announcer_update(&s_announcer, &s_input, now_ms);
}

/* The only clip said between two times, asked every 20 ms. */
static voice_clip_t said_between(int64_t from_ms, int64_t to_ms)
{
    voice_clip_t said = VOICE_CLIP_NONE;
    for (int64_t now = from_ms; now < to_ms; now += 20) {
        const voice_clip_t clip = at(now);
        assert(clip == VOICE_CLIP_NONE || said == VOICE_CLIP_NONE);
        if (clip != VOICE_CLIP_NONE) {
            said = clip;
        }
    }
    return said;
}

static void test_modes(void)
{
    start();
    announcer_mode_selected(&s_announcer, CONTROLLER_MODE_CLASSIC);
    announcer_mode_selected(&s_announcer, CONTROLLER_MODE_NUNCHUK);
    s_input.busy = true; /* Still rumbling. */
    assert(said_between(0, 1000) == VOICE_CLIP_NONE);
    s_input.busy = false;
    assert(at(1000) == VOICE_CLIP_NUNCHUK); /* Only the latest mode. */
    assert(said_between(1020, 60000) == VOICE_CLIP_NONE);
    announcer_mode_selected(&s_announcer, CONTROLLER_MODE_REMOTE);
    assert(at(60000) == VOICE_CLIP_WII_REMOTE);
}

static void test_wii_connection(void)
{
    start();
    assert(said_between(0, 60000) == VOICE_CLIP_NONE); /* It was never there. */
    s_input.wii_connected = true;
    assert(said_between(60000, 60000 + ANNOUNCE_CONNECTED_AFTER_MS) == VOICE_CLIP_NONE);
    assert(said_between(60000 + ANNOUNCE_CONNECTED_AFTER_MS, 70000) == VOICE_CLIP_CONNECTED);
    /* A short drop goes unmentioned. */
    s_input.wii_connected = false;
    assert(said_between(70000, 70000 + ANNOUNCE_DISCONNECTED_AFTER_MS) == VOICE_CLIP_NONE);
    s_input.wii_connected = true;
    assert(said_between(75000, 90000) == VOICE_CLIP_NONE);
    s_input.wii_connected = false;
    assert(said_between(90000, 100000) == VOICE_CLIP_DISCONNECTED);
}

static void test_gamepad_that_comes_back(void)
{
    start();
    s_input.wii_connected = true;
    assert(said_between(0, 10000) == VOICE_CLIP_CONNECTED);
    s_input.can_speak = false;
    announcer_mode_selected(&s_announcer, CONTROLLER_MODE_CLASSIC);
    assert(said_between(10000, 20000) == VOICE_CLIP_NONE);
    s_input.can_speak = true;
    assert(said_between(20000, 30000) == VOICE_CLIP_CONNECTED);
    /* The Wii went away while the gamepad was off: old news. */
    s_input.can_speak = false;
    s_input.wii_connected = false;
    assert(said_between(30000, 40000) == VOICE_CLIP_NONE);
    s_input.can_speak = true;
    assert(said_between(40000, 60000) == VOICE_CLIP_NONE);
}

int main(void)
{
    test_modes();
    test_wii_connection();
    test_gamepad_that_comes_back();
    puts("all announcer tests passed");
    return 0;
}
