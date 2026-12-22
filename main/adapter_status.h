/* SPDX-License-Identifier: MIT */
/* What the phone panel shows, and its wire format. No Bluetooth in here. */
#ifndef ADAPTER_STATUS_H
#define ADAPTER_STATUS_H

#include <stdbool.h>
#include <stdint.h>

#define ADAPTER_STATUS_VERSION 1
#define ADAPTER_STATUS_SIZE 16 /* Fits one notification at the smallest MTU (20). */
#define ADAPTER_BATTERY_UNKNOWN 0xff

typedef struct {
    uint8_t mode; /**< controller_mode_t */
    bool gamepad_connected;
    bool wii_connected;
    bool syncing;
    uint8_t battery_percent; /**< 0..100 or ADAPTER_BATTERY_UNKNOWN */
    uint8_t player_leds;
    uint8_t wii_disconnect_reason;
    uint32_t uptime_s;
    uint16_t wii_drops;
    uint16_t gamepad_drops;
    uint16_t free_heap_kb;
} adapter_status_t;

/**
 * Little endian: 0 version, 1 mode, 2 flags (1 gamepad, 2 Wii, 4 syncing),
 * 3 battery, 4 player LEDs, 5 disconnect reason, 6 uptime (4), 10 Wii drops
 * (2), 12 gamepad drops (2), 14 free heap in KB (2).
 */
void adapter_status_pack(const adapter_status_t *status, uint8_t out[ADAPTER_STATUS_SIZE]);

/** Something the user would notice changed (not just uptime or heap). */
bool adapter_status_differs(const adapter_status_t *a, const adapter_status_t *b);

#endif
