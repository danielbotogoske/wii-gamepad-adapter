/* SPDX-License-Identifier: MIT */
/* Decides what the gamepad says, and when. No Bluetooth in here. */
#ifndef ANNOUNCER_H
#define ANNOUNCER_H

#include <stdbool.h>
#include <stdint.h>

#include "input_map.h"

typedef enum {
    VOICE_CLIP_WII_REMOTE,
    VOICE_CLIP_CLASSIC,
    VOICE_CLIP_NUNCHUK,
    VOICE_CLIP_CONNECTED,
    VOICE_CLIP_DISCONNECTED,
    VOICE_CLIP_COUNT,
    VOICE_CLIP_NONE = VOICE_CLIP_COUNT,
} voice_clip_t;

/** The Wii sets the link up first; speech would compete for the radio. */
#define ANNOUNCE_CONNECTED_AFTER_MS 2500
/** A Wii that is back by then was never announced as gone. */
#define ANNOUNCE_DISCONNECTED_AFTER_MS 4000

typedef struct {
    voice_clip_t mode_clip; /* Waiting to be said, or VOICE_CLIP_NONE. */
    bool wii_connected;
    bool said_connected;
    int64_t wii_changed_ms;
} announcer_t;

typedef struct {
    bool can_speak;     /**< A gamepad with a speaker is ready and voices are on. */
    bool busy;          /**< It is speaking or rumbling, or the radio is paging the Wii. */
    bool wii_connected;
} announcer_input_t;

#define ANNOUNCER_INIT {.mode_clip = VOICE_CLIP_NONE}

void announcer_mode_selected(announcer_t *announcer, controller_mode_t mode);
/** Call regularly. Returns the clip to say now, or VOICE_CLIP_NONE. */
voice_clip_t announcer_update(announcer_t *announcer, const announcer_input_t *input, int64_t now_ms);

#endif
