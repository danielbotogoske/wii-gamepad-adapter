/* SPDX-License-Identifier: MIT */
/* When to look for new gamepads. No Bluetooth in here. */
#ifndef GAMEPAD_SEARCH_H
#define GAMEPAD_SEARCH_H

#include <stdbool.h>
#include <stdint.h>

/* An inquiry keeps the radio busy for 3.8 s out of every 5 to 6.4 s, and a
 * gamepad that reconnects can only be heard in between. So once a gamepad is
 * known, spend most of the time listening for it. */
#define SEARCH_FIRST_LISTEN_MS 15000
#define SEARCH_LISTEN_MS 10000
/* Long enough for one whole inquiry, wherever in its period it starts. */
#define SEARCH_INQUIRY_MS 10500
/* A gamepad that is connecting gets the radio to itself for this long. */
#define SEARCH_CONNECTING_MS 10000

typedef struct {
    bool waiting;    /**< No gamepad, and no sync window open. */
    bool known;      /**< A gamepad was used before, so it may reconnect. */
    bool connecting; /**< A gamepad is being connected right now. */
} gamepad_search_input_t;

typedef struct {
    bool waiting;
    bool connecting;
    bool inquiring;
    int64_t phase_until_ms;
    int64_t connecting_until_ms;
} gamepad_search_t;

/* Some gamepads nearby are found again and again but never finish connecting,
 * and each attempt keeps the adapter from its own gamepad for 20 seconds. */
#define FAILING_GAMEPADS 4
#define FAILING_ATTEMPTS 2
#define FAILING_IGNORE_MS (5 * 60 * 1000)

typedef struct {
    uint8_t address[6];
    uint8_t attempts; /**< 0 = free entry. */
    int64_t last_attempt_ms;
} failing_gamepad_t;

typedef struct {
    failing_gamepad_t entries[FAILING_GAMEPADS];
} failing_gamepads_t;

/** Call when a gamepad that is not connecting yet was found. False: leave it alone for now. */
bool failing_gamepads_may_try(failing_gamepads_t *list, const uint8_t address[6], int64_t now_ms);
/** It connected after all. */
void failing_gamepads_forget(failing_gamepads_t *list, const uint8_t address[6]);

/** Call often. Returns whether an inquiry should be running now. */
bool gamepad_search_update(gamepad_search_t *search, const gamepad_search_input_t *input, int64_t now_ms);

#endif
