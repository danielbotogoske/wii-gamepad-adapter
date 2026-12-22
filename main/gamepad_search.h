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

/** Call often. Returns whether an inquiry should be running now. */
bool gamepad_search_update(gamepad_search_t *search, const gamepad_search_input_t *input, int64_t now_ms);

#endif
