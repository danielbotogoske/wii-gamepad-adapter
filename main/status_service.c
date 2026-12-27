/* SPDX-License-Identifier: MIT */
#include "status_service.h"

#include <string.h>

#include <btstack.h>

#include "esp_log.h"
#include "status_service.gatt.h"

#define STATUS_HANDLE ATT_CHARACTERISTIC_7D1E0002_5C8B_4F7E_9A63_2B6F0C9D4E10_01_VALUE_HANDLE
#define STATUS_CONFIG_HANDLE ATT_CHARACTERISTIC_7D1E0002_5C8B_4F7E_9A63_2B6F0C9D4E10_01_CLIENT_CONFIGURATION_HANDLE
#define COMMAND_HANDLE ATT_CHARACTERISTIC_7D1E0003_5C8B_4F7E_9A63_2B6F0C9D4E10_01_VALUE_HANDLE

#define REFRESH_MS 1000
/* Seldom, in units of 0.625 ms: the radio belongs to the gamepad and the Wii. */
#define ADVERTISING_INTERVAL 1600 /* 1 s */
/* Units of 1.25 ms / events / 10 ms. */
#define CONNECTION_INTERVAL_MIN 80  /* 100 ms */
#define CONNECTION_INTERVAL_MAX 160 /* 200 ms */
#define CONNECTION_LATENCY 2
#define CONNECTION_TIMEOUT 600 /* 6 s */

static const char *TAG = "panel";

static const uint8_t k_advertisement[] = {
    /* General discoverable, no BR/EDR */
    2, BLUETOOTH_DATA_TYPE_FLAGS, 0x06,
    17, BLUETOOTH_DATA_TYPE_COMPLETE_LIST_OF_128_BIT_SERVICE_CLASS_UUIDS,
    0x10, 0x4e, 0x9d, 0x0c, 0x6f, 0x2b, 0x63, 0x9a, 0x7e, 0x4f, 0x8b, 0x5c, 0x01, 0x00, 0x1e, 0x7d,
};
_Static_assert(sizeof(k_advertisement) <= 31, "advertisement too long");

static const uint8_t k_scan_response[] = {
    12, BLUETOOTH_DATA_TYPE_COMPLETE_LOCAL_NAME, 'W', 'i', 'i', ' ', 'A', 'd', 'a', 'p', 't', 'e', 'r',
};

static status_service_callbacks_t s_callbacks;
/* The phone that asked for notifications. BLE gamepads also show up as ATT
 * clients, but never subscribe. */
static hci_con_handle_t s_subscriber = HCI_CON_HANDLE_INVALID;
static adapter_status_t s_sent;
static int64_t s_sent_ms;

#define COLORS_SIZE (CONTROLLER_MODE_COUNT * sizeof(light_color_t))
#define SETTINGS_SIZE \
    (1 + sizeof(button_map_t) + 2 + 2 + sizeof(((profile_list_t *)0)->names) + COLORS_SIZE + 1 + \
     sizeof(radio_timing_t) + 1 + sizeof(stick_percent_t) + 2)

static void pack_settings(uint8_t out[SETTINGS_SIZE])
{
    const profile_t *profile = s_callbacks.get_profile();
    const profile_list_t *profiles = s_callbacks.get_profiles();
    *out++ = STATUS_BUTTON_MAP_VERSION;
    memcpy(out, &profile->buttons, sizeof(button_map_t));
    out += sizeof(button_map_t);
    *out++ = profile->tilt_step_deg;
    *out++ = profile->tilt_axis;
    *out++ = profiles->active;
    *out++ = PROFILE_COUNT;
    memcpy(out, profiles->names, sizeof(profiles->names));
    out += sizeof(profiles->names);
    memcpy(out, s_callbacks.get_colors(), COLORS_SIZE);
    out += COLORS_SIZE;
    *out++ = profile->pointer_source;
    const radio_timing_t timing = s_callbacks.get_radio_timing();
    memcpy(out, &timing, sizeof(timing));
    out += sizeof(timing);
    *out++ = profile->button_tilt_deg;
    *out++ = profile->stick_deadzones.left;
    *out++ = profile->stick_deadzones.right;
    *out++ = s_callbacks.get_brightness();
    *out = s_callbacks.get_voice_volume();
}

static uint16_t on_read(hci_con_handle_t connection, uint16_t handle, uint16_t offset, uint8_t *buffer, uint16_t size)
{
    if (handle == STATUS_HANDLE) {
        adapter_status_t status;
        uint8_t packed[ADAPTER_STATUS_SIZE + SETTINGS_SIZE];
        s_callbacks.get_status(&status);
        adapter_status_pack(&status, packed);
        pack_settings(packed + ADAPTER_STATUS_SIZE);
        return att_read_callback_handle_blob(packed, sizeof(packed), offset, buffer, size);
    }
    if (handle == STATUS_CONFIG_HANDLE) {
        const uint16_t config =
            connection == s_subscriber ? GATT_CLIENT_CHARACTERISTICS_CONFIGURATION_NOTIFICATION : 0;
        return att_read_callback_handle_little_endian_16(config, offset, buffer, size);
    }
    return 0;
}

static int subscribe(hci_con_handle_t connection, const uint8_t *data, uint16_t size)
{
    if (size != 2) {
        return ATT_ERROR_INVALID_ATTRIBUTE_VALUE_LENGTH;
    }
    if (little_endian_read_16(data, 0) & GATT_CLIENT_CHARACTERISTICS_CONFIGURATION_NOTIFICATION) {
        ESP_LOGI(TAG, "Phone connected");
        s_subscriber = connection;
        s_sent_ms = 0;
        gap_request_connection_parameter_update(connection, CONNECTION_INTERVAL_MIN, CONNECTION_INTERVAL_MAX,
                                                CONNECTION_LATENCY, CONNECTION_TIMEOUT);
    } else if (s_subscriber == connection) {
        s_subscriber = HCI_CON_HANDLE_INVALID;
    }
    return ATT_ERROR_SUCCESS;
}

static bool command_is_done(const uint8_t *data, uint16_t size)
{
    if (size == 0) {
        return false;
    }
    const uint8_t *args = data + 1;
    const uint16_t count = size - 1;
    switch (data[0]) {
    case STATUS_COMMAND_SET_MODE:
        return count == 1 && s_callbacks.set_mode(args[0]);
    case STATUS_COMMAND_SYNC:
        if (count == 0) {
            s_callbacks.start_sync();
        }
        return count == 0;
    case STATUS_COMMAND_SET_BUTTON:
        return count == 3 && s_callbacks.set_button(args[0], args[1], args[2]);
    case STATUS_COMMAND_RESET_BUTTONS:
        return count == 1 && s_callbacks.reset_buttons(args[0]);
    case STATUS_COMMAND_SET_TILT_STEP:
        return count == 1 && s_callbacks.set_tilt_step(args[0]);
    case STATUS_COMMAND_SET_TILT_AXIS:
        return count == 1 && s_callbacks.set_tilt_axis(args[0]);
    case STATUS_COMMAND_CREATE_PROFILE:
        return s_callbacks.create_profile(args, count);
    case STATUS_COMMAND_SELECT_PROFILE:
        return count == 1 && s_callbacks.select_profile(args[0]);
    case STATUS_COMMAND_DELETE_PROFILE:
        return count == 1 && s_callbacks.delete_profile(args[0]);
    case STATUS_COMMAND_SET_COLOR:
        return count == 4 && s_callbacks.set_color(args[0], (light_color_t){args[1], args[2], args[3]});
    case STATUS_COMMAND_SET_POINTER_SOURCE:
        return count == 1 && s_callbacks.set_pointer_source(args[0]);
    case STATUS_COMMAND_SET_RADIO_TIMING:
        return count == 3 && s_callbacks.set_radio_timing((radio_timing_t){args[0], args[1], args[2]});
    case STATUS_COMMAND_SET_BUTTON_TILT:
        return count == 1 && s_callbacks.set_button_tilt(args[0]);
    case STATUS_COMMAND_SET_STICK_DEADZONES:
        return count == 2 && s_callbacks.set_stick_deadzones((stick_percent_t){args[0], args[1]});
    case STATUS_COMMAND_SET_BRIGHTNESS:
        return count == 1 && s_callbacks.set_brightness(args[0]);
    case STATUS_COMMAND_SET_VOICE_VOLUME:
        return count == 1 && s_callbacks.set_voice_volume(args[0]);
    default:
        return false;
    }
}

static int on_write(hci_con_handle_t connection, uint16_t handle, uint16_t transaction_mode, uint16_t offset,
                    uint8_t *buffer, uint16_t size)
{
    if (transaction_mode != ATT_TRANSACTION_MODE_NONE) {
        return ATT_ERROR_SUCCESS;
    }
    if (offset != 0) {
        return ATT_ERROR_INVALID_OFFSET;
    }
    switch (handle) {
    case STATUS_CONFIG_HANDLE:
        return subscribe(connection, buffer, size);
    case COMMAND_HANDLE:
        return command_is_done(buffer, size) ? ATT_ERROR_SUCCESS : ATT_ERROR_VALUE_NOT_ALLOWED;
    default:
        return ATT_ERROR_WRITE_NOT_PERMITTED;
    }
}

static void on_packet(uint8_t packet_type, uint16_t channel, uint8_t *packet, uint16_t size)
{
    (void)channel;
    (void)size;
    if (packet_type == HCI_EVENT_PACKET && hci_event_packet_get_type(packet) == ATT_EVENT_DISCONNECTED &&
        att_event_disconnected_get_handle(packet) == s_subscriber) {
        ESP_LOGI(TAG, "Phone disconnected");
        s_subscriber = HCI_CON_HANDLE_INVALID;
    }
}

void status_service_init(const status_service_callbacks_t *callbacks)
{
    bd_addr_t no_address = {0};
    s_callbacks = *callbacks;
    att_server_init(profile_data, on_read, on_write);
    att_server_register_packet_handler(on_packet);
    gap_advertisements_set_params(ADVERTISING_INTERVAL, ADVERTISING_INTERVAL, 0, 0, no_address, 0x07, 0x00);
    gap_advertisements_set_data(sizeof(k_advertisement), (uint8_t *)k_advertisement);
    gap_scan_response_set_data(sizeof(k_scan_response), (uint8_t *)k_scan_response);
    gap_advertisements_enable(1);
}

void status_service_tick(int64_t now_ms)
{
    adapter_status_t status;
    uint8_t packed[ADAPTER_STATUS_SIZE + ADAPTER_PAUSES_SIZE + ADAPTER_STICKS_SIZE];
    uint16_t size = ADAPTER_STATUS_SIZE;
    if (s_subscriber == HCI_CON_HANDLE_INVALID) {
        return;
    }
    s_callbacks.get_status(&status);
    if (now_ms - s_sent_ms < REFRESH_MS && !adapter_status_differs(&status, &s_sent)) {
        return;
    }
    adapter_status_pack(&status, packed);
    /* A notification has a header of 3 bytes. */
    if (att_server_get_mtu(s_subscriber) >= sizeof(packed) + 3) {
        wii_pauses_t pauses;
        s_callbacks.get_pauses(&pauses);
        wii_pauses_pack(&pauses, packed + ADAPTER_STATUS_SIZE);
        const stick_percent_t sticks = s_callbacks.get_sticks();
        packed[ADAPTER_STATUS_SIZE + ADAPTER_PAUSES_SIZE] = sticks.left;
        packed[ADAPTER_STATUS_SIZE + ADAPTER_PAUSES_SIZE + 1] = sticks.right;
        size = sizeof(packed);
    }
    /* Busy: the next tick tries again. */
    if (att_server_notify(s_subscriber, STATUS_HANDLE, packed, size) == ERROR_CODE_SUCCESS) {
        s_sent = status;
        s_sent_ms = now_ms;
    }
}
