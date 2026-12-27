/* SPDX-License-Identifier: MIT */
/* What the phone panel shows, and its wire format. No Bluetooth in here. */
#ifndef ADAPTER_STATUS_H
#define ADAPTER_STATUS_H

#include <stdbool.h>
#include <stdint.h>

#define ADAPTER_STATUS_VERSION 1
#define ADAPTER_STATUS_SIZE 20 /* Fits one notification at the smallest MTU (20). */
#define ADAPTER_PAUSES_SIZE 4
#define ADAPTER_BATTERY_UNKNOWN 0xff
#define ADAPTER_DELAY_UNKNOWN UINT32_MAX

typedef struct {
    uint8_t mode; /**< controller_mode_t */
    bool gamepad_connected;
    bool wii_connected;
    bool syncing;
    uint8_t battery_percent; /**< 0..100 or ADAPTER_BATTERY_UNKNOWN */
    uint8_t pointer_source; /**< pointer_source_t */
    uint8_t player_leds;
    uint8_t wii_disconnect_reason;
    uint32_t uptime_s;
    uint16_t wii_drops;
    uint16_t gamepad_drops;
    uint16_t free_heap_kb;
    uint16_t gamepad_rate_hz; /**< Reports received per second. */
    uint16_t wii_rate_hz;     /**< Reports sent per second. */
    uint32_t button_delay_us; /**< Average time inside the adapter, or ADAPTER_DELAY_UNKNOWN. */
    uint32_t button_delay_max_us;
} adapter_status_t;

/** How evenly the reports to the Wii leave. */
typedef struct {
    uint16_t count;             /**< Pauses the game notices, since power-on; wraps. */
    uint8_t longest_ms;         /**< In the last second. */
    uint8_t largest_completion; /**< Packets reported as delivered at once, in the last second. */
} wii_pauses_t;

/** Little endian, in the order above. */
void wii_pauses_pack(const wii_pauses_t *pauses, uint8_t out[ADAPTER_PAUSES_SIZE]);

/** The sticks before their deadzone, stick_percent_t: follows the pauses. */
#define ADAPTER_STICKS_SIZE 2

/**
 * Little endian: 0 version, 1 mode, 2 flags (1 gamepad, 2 Wii, 4 syncing,
 * 8 and 16 pointer_source_t), 3 battery, 4 player LEDs, 5 disconnect reason, 6 uptime (4), 10 Wii drops
 * (2), 12 gamepad drops (2), 14 free heap in KB (2), 16 gamepad rate in 4 Hz,
 * 17 Wii rate in Hz, 18 average and 19 longest button delay in 0.1 ms (0xff:
 * not measured yet). Version 1 panels ignore what follows byte 15.
 */
void adapter_status_pack(const adapter_status_t *status, uint8_t out[ADAPTER_STATUS_SIZE]);

/** Something the user would notice changed (not just uptime, heap or timing). */
bool adapter_status_differs(const adapter_status_t *a, const adapter_status_t *b);

#endif
