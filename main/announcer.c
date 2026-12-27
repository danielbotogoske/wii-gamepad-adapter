/* SPDX-License-Identifier: MIT */
#include "announcer.h"

static voice_clip_t mode_clip(controller_mode_t mode)
{
    switch (mode) {
    case CONTROLLER_MODE_REMOTE:
        return VOICE_CLIP_WII_REMOTE;
    case CONTROLLER_MODE_CLASSIC:
        return VOICE_CLIP_CLASSIC;
    case CONTROLLER_MODE_NUNCHUK:
        return VOICE_CLIP_NUNCHUK;
    default:
        return VOICE_CLIP_NONE;
    }
}

void announcer_mode_selected(announcer_t *announcer, controller_mode_t mode)
{
    announcer->mode_clip = mode_clip(mode);
}

voice_clip_t announcer_update(announcer_t *announcer, const announcer_input_t *input, int64_t now_ms)
{
    if (input->wii_connected != announcer->wii_connected) {
        announcer->wii_connected = input->wii_connected;
        announcer->wii_changed_ms = now_ms;
    }
    if (!input->can_speak) {
        /* Nobody heard it: a gamepad that comes back is told again. */
        announcer->mode_clip = VOICE_CLIP_NONE;
        announcer->said_connected = false;
        announcer->wii_changed_ms = now_ms;
        return VOICE_CLIP_NONE;
    }
    if (input->busy) {
        return VOICE_CLIP_NONE;
    }
    if (announcer->mode_clip != VOICE_CLIP_NONE) {
        const voice_clip_t clip = announcer->mode_clip;
        announcer->mode_clip = VOICE_CLIP_NONE;
        return clip;
    }
    const int64_t settled_ms = now_ms - announcer->wii_changed_ms;
    const int64_t wait_ms = input->wii_connected ? ANNOUNCE_CONNECTED_AFTER_MS : ANNOUNCE_DISCONNECTED_AFTER_MS;
    if (input->wii_connected == announcer->said_connected || settled_ms < wait_ms) {
        return VOICE_CLIP_NONE;
    }
    announcer->said_connected = input->wii_connected;
    return input->wii_connected ? VOICE_CLIP_CONNECTED : VOICE_CLIP_DISCONNECTED;
}
