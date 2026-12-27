/* SPDX-License-Identifier: MIT */
/* Bluetooth LE service for the phone panel (web/index.html). BTstack thread only. */
#ifndef STATUS_SERVICE_H
#define STATUS_SERVICE_H

#include <stdint.h>

#include "adapter_status.h"
#include "profile.h"
#include "settings_store.h"

/** First byte written to the command characteristic. */
typedef enum {
    STATUS_COMMAND_SET_MODE = 1, /**< Second byte: controller_mode_t. */
    STATUS_COMMAND_SYNC = 2,     /**< Open the Wii sync window. */
    STATUS_COMMAND_SET_BUTTON = 3, /**< Mode, pad_button_t, wii_action_t. Applies at once. */
    STATUS_COMMAND_RESET_BUTTONS = 4, /**< Mode: back to its default buttons. */
    STATUS_COMMAND_SET_TILT_STEP = 5, /**< Degrees, 0 = smooth. Applies at once. */
    STATUS_COMMAND_SET_TILT_AXIS = 6, /**< tilt_axis_t. Applies at once. */
    STATUS_COMMAND_CREATE_PROFILE = 7, /**< UTF-8 name: copies the active profile and selects the copy. */
    STATUS_COMMAND_SELECT_PROFILE = 8, /**< Slot. */
    STATUS_COMMAND_DELETE_PROFILE = 9, /**< Slot; not 0. */
    STATUS_COMMAND_SET_COLOR = 10,     /**< Mode, red, green, blue. */
    STATUS_COMMAND_SET_POINTER_SOURCE = 11, /**< pointer_source_t. Applies at once. */
    STATUS_COMMAND_SET_RADIO_TIMING = 12, /**< The fields of radio_timing_t. Applies at once. */
    STATUS_COMMAND_SET_BUTTON_TILT = 13, /**< Degrees of a fully pressed tilt button. */
    STATUS_COMMAND_SET_STICK_DEADZONES = 14, /**< Left and right, percent. Applies at once. */
    STATUS_COMMAND_SET_BRIGHTNESS = 15, /**< Percent of the light bar, 0 = off. */
    STATUS_COMMAND_SET_VOICE_VOLUME = 16, /**< Percent, 0 = off. Says the mode as a sample. */
} status_command_t;

/**
 * Reading the status characteristic returns the status, STATUS_BUTTON_MAP_VERSION,
 * and the active profile's buttons (modes x buttons), tilt step in degrees and
 * tilt_axis_t. Then come the active slot, the number of slots, their names
 * (PROFILE_NAME_SIZE each, empty = free), a color per mode, pointer_source_t,
 * the fields of radio_timing_t, the button tilt in degrees, the left and right
 * stick deadzones, the light bar's brightness and the voice volume in percent.
 * New fields go at the end. Notifications carry the status and, when the phone takes more than
 * 20 bytes, wii_pauses_t and how far each stick is from the center in percent.
 * A characteristic of its own would be hidden from phones that remember the old
 * service.
 */
#define STATUS_BUTTON_MAP_VERSION 1

typedef struct {
    void (*get_status)(adapter_status_t *out);
    void (*get_pauses)(wii_pauses_t *out);
    stick_percent_t (*get_sticks)(void);
    /** Returns false when the mode does not exist. */
    bool (*set_mode)(uint8_t mode);
    void (*start_sync)(void);
    /** What returns bool returns false when an argument does not exist. */
    bool (*set_button)(uint8_t mode, uint8_t button, uint8_t action);
    bool (*reset_buttons)(uint8_t mode);
    bool (*set_tilt_step)(uint8_t degrees);
    bool (*set_tilt_axis)(uint8_t axis);
    const profile_t *(*get_profile)(void);
    const profile_list_t *(*get_profiles)(void);
    bool (*create_profile)(const uint8_t *name, uint16_t size);
    bool (*select_profile)(uint8_t slot);
    bool (*delete_profile)(uint8_t slot);
    /** One per mode. */
    const light_color_t *(*get_colors)(void);
    bool (*set_color)(uint8_t mode, light_color_t color);
    bool (*set_pointer_source)(uint8_t source);
    bool (*set_button_tilt)(uint8_t degrees);
    bool (*set_stick_deadzones)(stick_percent_t deadzones);
    uint8_t (*get_brightness)(void);
    bool (*set_brightness)(uint8_t percent);
    uint8_t (*get_voice_volume)(void);
    bool (*set_voice_volume)(uint8_t percent);
    radio_timing_t (*get_radio_timing)(void);
    bool (*set_radio_timing)(radio_timing_t timing);
} status_service_callbacks_t;

/** Call once Bluetooth is up (after sm_init). */
void status_service_init(const status_service_callbacks_t *callbacks);
/** Call regularly: sends the status when it changed, and every few seconds. */
void status_service_tick(int64_t now_ms);

#endif
