/* SPDX-License-Identifier: MIT */
/* Plays short recorded clips on the speaker of a DualShock 4. BTstack thread only. */
#ifndef VOICE_H
#define VOICE_H

#include <stdbool.h>
#include <stdint.h>

#include <uni.h>

#include "announcer.h"

#define VOICE_VOLUME_MAX 100
#define VOICE_VOLUME_DEFAULT 80

bool voice_is_supported(const uni_hid_device_t *d);
/** Does nothing while another clip is playing. */
void voice_say(uni_hid_device_t *d, voice_clip_t clip, uint8_t volume_percent);
bool voice_is_speaking(void);
/** The gamepad is gone: forget about it without sending anything. */
void voice_abandon(void);

#endif
