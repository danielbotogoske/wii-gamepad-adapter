/* SPDX-License-Identifier: MIT */
/* Bluetooth LE service for the phone panel (web/index.html). BTstack thread only. */
#ifndef STATUS_SERVICE_H
#define STATUS_SERVICE_H

#include <stdint.h>

#include "adapter_status.h"
#include "button_map.h"

/** First byte written to the command characteristic. */
typedef enum {
    STATUS_COMMAND_SET_MODE = 1, /**< Second byte: controller_mode_t. */
    STATUS_COMMAND_SYNC = 2,     /**< Open the Wii sync window. */
    STATUS_COMMAND_SET_BUTTON = 3, /**< Mode, pad_button_t, wii_action_t. Applies at once. */
    STATUS_COMMAND_RESET_BUTTONS = 4, /**< Mode: back to its default buttons. */
    STATUS_COMMAND_SET_TILT_STEP = 5, /**< Degrees, 0 = smooth. Applies at once. */
    STATUS_COMMAND_SET_TILT_AXIS = 6, /**< tilt_axis_t. Applies at once. */
} status_command_t;

/**
 * Reading the status characteristic returns the status, this byte, the
 * button map (modes x buttons), the tilt step in degrees and the tilt_axis_t.
 * Notifications carry the status alone. A characteristic of its own would be
 * hidden from phones that remember the old service.
 */
#define STATUS_BUTTON_MAP_VERSION 1

typedef struct {
    void (*get_status)(adapter_status_t *out);
    /** Returns false when the mode does not exist. */
    bool (*set_mode)(uint8_t mode);
    void (*start_sync)(void);
    const button_map_t *(*get_button_map)(void);
    /** These return false when an argument does not exist. */
    bool (*set_button)(uint8_t mode, uint8_t button, uint8_t action);
    bool (*reset_buttons)(uint8_t mode);
    uint8_t (*get_tilt_step)(void);
    bool (*set_tilt_step)(uint8_t degrees);
    uint8_t (*get_tilt_axis)(void);
    bool (*set_tilt_axis)(uint8_t axis);
} status_service_callbacks_t;

/** Call once Bluetooth is up (after sm_init). */
void status_service_init(const status_service_callbacks_t *callbacks);
/** Call regularly: sends the status when it changed, and every few seconds. */
void status_service_tick(int64_t now_ms);

#endif
