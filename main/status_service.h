/* SPDX-License-Identifier: MIT */
/* Bluetooth LE service for the phone panel (web/index.html). BTstack thread only. */
#ifndef STATUS_SERVICE_H
#define STATUS_SERVICE_H

#include <stdint.h>

#include "adapter_status.h"

/** First byte written to the command characteristic. */
typedef enum {
    STATUS_COMMAND_SET_MODE = 1, /**< Second byte: controller_mode_t. */
    STATUS_COMMAND_SYNC = 2,     /**< Open the Wii sync window. */
} status_command_t;

typedef struct {
    void (*get_status)(adapter_status_t *out);
    /** Returns false when the mode does not exist. */
    bool (*set_mode)(uint8_t mode);
    void (*start_sync)(void);
} status_service_callbacks_t;

/** Call once Bluetooth is up (after sm_init). */
void status_service_init(const status_service_callbacks_t *callbacks);
/** Call regularly: sends the status when it changed, and every few seconds. */
void status_service_tick(int64_t now_ms);

#endif
