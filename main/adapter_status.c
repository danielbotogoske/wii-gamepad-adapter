/* SPDX-License-Identifier: MIT */
#include "adapter_status.h"

#include <string.h>

static void put_le16(uint8_t *out, uint16_t value)
{
    out[0] = (uint8_t)value;
    out[1] = (uint8_t)(value >> 8);
}

static uint8_t saturate(uint32_t value, uint8_t limit)
{
    return value > limit ? limit : (uint8_t)value;
}

static uint8_t delay_units(uint32_t delay_us)
{
    return delay_us == ADAPTER_DELAY_UNKNOWN ? 0xff : saturate((delay_us + 50) / 100, 0xfe);
}

void adapter_status_pack(const adapter_status_t *status, uint8_t out[ADAPTER_STATUS_SIZE])
{
    out[0] = ADAPTER_STATUS_VERSION;
    out[1] = status->mode;
    out[2] = (uint8_t)((status->gamepad_connected ? 0x01 : 0) | (status->wii_connected ? 0x02 : 0) |
                       (status->syncing ? 0x04 : 0) | (status->pointer_source & 0x03) << 3);
    out[3] = status->battery_percent;
    out[4] = status->player_leds;
    out[5] = status->wii_disconnect_reason;
    put_le16(out + 6, (uint16_t)status->uptime_s);
    put_le16(out + 8, (uint16_t)(status->uptime_s >> 16));
    put_le16(out + 10, status->wii_drops);
    put_le16(out + 12, status->gamepad_drops);
    put_le16(out + 14, status->free_heap_kb);
    out[16] = saturate((status->gamepad_rate_hz + 2u) / 4u, 0xff);
    out[17] = saturate(status->wii_rate_hz, 0xff);
    out[18] = delay_units(status->button_delay_us);
    out[19] = delay_units(status->button_delay_max_us);
}

void wii_pauses_pack(const wii_pauses_t *pauses, uint8_t out[ADAPTER_PAUSES_SIZE])
{
    put_le16(out, pauses->count);
    out[2] = pauses->longest_ms;
    out[3] = pauses->largest_completion;
}

bool adapter_status_differs(const adapter_status_t *a, const adapter_status_t *b)
{
    adapter_status_t x = *a;
    adapter_status_t y = *b;
    uint8_t packed_x[ADAPTER_STATUS_SIZE];
    uint8_t packed_y[ADAPTER_STATUS_SIZE];
    x.uptime_s = y.uptime_s = 0;
    x.free_heap_kb = y.free_heap_kb = 0;
    x.gamepad_rate_hz = y.gamepad_rate_hz = 0;
    x.wii_rate_hz = y.wii_rate_hz = 0;
    x.button_delay_us = y.button_delay_us = 0;
    x.button_delay_max_us = y.button_delay_max_us = 0;
    adapter_status_pack(&x, packed_x);
    adapter_status_pack(&y, packed_y);
    return memcmp(packed_x, packed_y, sizeof(packed_x)) != 0;
}
