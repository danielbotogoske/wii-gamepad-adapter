/* SPDX-License-Identifier: MIT */
/*
 * Wii Gamepad Adapter: a modern Bluetooth gamepad shows up on a Wii as a
 * Wii Remote with a Classic Controller plugged in.
 *
 * One original ESP32 is both:
 *   - an HID host for one modern gamepad (Bluepad32: DualSense, DualShock 4,
 *     Switch Pro, 8BitDo, Xbox, Stadia, ...), and
 *   - a Wii Remote with a Classic Controller plugged in (WiimoteAnything).
 *
 * Both share one BTstack instance. WiimoteAnything owns L2CAP PSM 0x11/0x13
 * and hands every non-console channel to Bluepad32 (see wiimote_btstack.h).
 *
 * Everything below runs on the BTstack thread: Bluepad32 platform callbacks,
 * WiimoteAnything callbacks, and the 20 ms housekeeping timer. So the
 * Bluepad32 "_unsafe" functions are the right ones to call.
 *
 * Pairing, once:
 *   1. Flash and boot. Put the gamepad in pairing mode (DualSense: Create+PS;
 *      8BitDo: switch it on in a mode, then hold Pair; see README.md).
 *   2. When the gamepad is ready, the sync window opens by itself for 20 s:
 *      press the red SYNC button on the Wii.
 *      (Later: press BOOT, or hold Select+Start for 3 s, to sync again.)
 * Afterwards both are remembered. Press PS/Home on the gamepad: it reconnects
 * to the ESP32, and the ESP32 reconnects to the Wii (any button retries).
 * Hold BOOT for 5 s to forget the Wii and all gamepads.
 *
 * Modes: hold Share/Select + D-pad left (Wii Remote sideways), up (Classic
 * Controller) or right (Nunchuk) for 1 s. The gamepad rumbles 1, 2 or 3 times.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <btstack_port_esp32.h>
#include <btstack_run_loop.h>
#include <btstack_stdio_esp32.h>
#include <uni.h>

#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "nvs.h"
#include "sdkconfig.h"

#include "gamepad_search.h"
#include "input_map.h"
#include "status_service.h"
#include "wiimote.h"
#include "wiimote_btstack.h"

#ifndef CONFIG_BLUEPAD32_PLATFORM_CUSTOM
#error "Set CONFIG_BLUEPAD32_PLATFORM_CUSTOM=y (see sdkconfig.defaults)"
#endif

/* ------------------------------------------------------------ options -- */

/* BOOT button on most dev boards. Short press: sync. Hold 5 s: forget all. -1 disables. */
#define ADAPTER_SYNC_GPIO 0
/* BLE gamepads (Xbox Wireless on current firmware, Stadia, Steam, some 8BitDo
 * models). Scanning only runs while no gamepad is connected, so this costs the
 * console link nothing once a gamepad is in use. 0: Bluetooth Classic only. */
#define ADAPTER_ENABLE_BLE 1
/* Phone panel over Bluetooth LE (web/index.html). Needs ADAPTER_ENABLE_BLE. */
#define ADAPTER_ENABLE_PANEL 1
/* Mode on the very first boot; afterwards the last one used is remembered. */
#define ADAPTER_DEFAULT_MODE CONTROLLER_MODE_CLASSIC

#define SYNC_COMBO_HOLD_MS 3000
#define FORGET_HOLD_MS 5000
#define MODE_COMBO_HOLD_MS 1000
/* The extension stays unplugged this long, so the console notices the swap. */
#define EXTENSION_SWAP_MS 500
#define SAVE_SETTINGS_DELAY_MS 1500
#define MODE_PULSE_ON_MS 150
#define MODE_PULSE_PERIOD_MS 400
#define IR_DOT_SIZE 3
#define NVS_NAMESPACE "wii_adapter"
#define NVS_KEY_MODE "mode"
#define NVS_KEY_BUTTON_MAP "buttons"
#define NVS_KEY_TILT_STEP "tilt_step"
#define NVS_KEY_TILT_AXIS "tilt_axis"
#define NVS_KEY_GAMEPAD_KNOWN "pad_known"
/* Page scan while waiting for a gamepad, in 0.625 ms: 22.5 ms every 320 ms.
 * The normal 11 ms every 1.28 s is what WiimoteAnything uses. */
#define WAITING_PAGE_SCAN_INTERVAL 0x0200
#define WAITING_PAGE_SCAN_WINDOW 0x0024
#define NORMAL_PAGE_SCAN_INTERVAL 0x0800
#define NORMAL_PAGE_SCAN_WINDOW 0x0012
/* Button presses retry a failed page at most this often. */
#define RECONNECT_RETRY_MS 1000
/* After the Wii dropped us (a game or homebrew app starting resets every
 * remote), page it again on our own, back to back, for this long, like a real
 * remote does. A Wii that "powered off" (reason 0x15) gets a shorter window:
 * IOS reloads report that too, and paging a console that really is off costs
 * nothing but radio time. */
#define AUTO_RECONNECT_WINDOW_MS 60000
#define AUTO_RECONNECT_POWER_OFF_MS 15000
#define AUTO_RECONNECT_FIRST_MS 200
#define AUTO_RECONNECT_GAP_MS 100
/* Re-page this soon after dropping a link on which the ESP32 is the slave. */
#define REPAGE_DELAY_MS 1000
#define RUMBLE_REFRESH_MS 4000
#define TICK_MS 20

static const char *TAG = "wii_adapter";

/* -------------------------------------------------------------- state -- */

static uni_hid_device_t *s_pad;
static bool s_wii_connected;
static bool s_syncing;
static bool s_scanning;
static bool s_waiting_for_gamepad;
static int64_t s_waiting_since_ms;
/* A Bluetooth Classic gamepad was used before, so it can page us. BLE ones
 * reconnect through the scan instead. -1 = not stored yet. */
static int8_t s_gamepad_known = -1;
static gamepad_search_t s_search;
static uint8_t s_wii_leds;
static bool s_rumble_on;
static int64_t s_rumble_sent_ms;
static int64_t s_last_connect_ms = -RECONNECT_RETRY_MS;
static uint8_t s_battery_sent;
static int64_t s_auto_reconnect_until_ms = -1;
static int64_t s_auto_next_page_ms;
static int64_t s_repage_at_ms = -1;
static bool s_we_dropped_wii;
static uint8_t s_gamepad_battery;
static uint16_t s_wii_drops;
static uint16_t s_gamepad_drops;

static uni_gamepad_t s_gamepad; /* Last report. */
static controller_mode_t s_mode = ADAPTER_DEFAULT_MODE;
static controller_mode_t s_mode_wanted;
static int64_t s_mode_combo_since_ms = -1;
static bool s_mute_until_release; /* The mode shortcut is still held. */
static int64_t s_plug_extension_at_ms = -1;
static int s_mode_pulses_left;
static int64_t s_next_pulse_ms;
static pointer_t s_pointer;
static button_map_t s_button_map;
static uint8_t s_tilt_step_deg = TILT_STEP_DEFAULT;
static tilt_axis_t s_tilt_axis = TILT_AXIS_ALL;
/* When to store what the panel changed; -1 = nothing to store. */
static int64_t s_save_settings_at_ms = -1;
static wii_input_t s_input; /* Last input sent. */
static motion_t s_motion;
static int64_t s_motion_us;

/* Timing for the phone panel, measured once a second. */
#define TIMING_WINDOW_MS 1000
static struct {
    int64_t since_ms;
    uint32_t gamepad_reports;
    uint16_t gamepad_rate_hz;
    uint16_t wii_rate_hz;
    uint32_t button_delay_us;
    uint32_t button_delay_max_us;
} s_timing = {.button_delay_us = ADAPTER_DELAY_UNKNOWN, .button_delay_max_us = ADAPTER_DELAY_UNKNOWN};
static int64_t s_combo_since_ms = -1;

static btstack_timer_source_t s_tick;
static int64_t s_boot_down_ms = -1;
static bool s_boot_long_fired;

static int64_t now_ms(void)
{
    return esp_timer_get_time() / 1000;
}

/* ------------------------------------------------------ orchestration -- */

static bool gamepad_is_connecting(void)
{
    static const bd_addr_t k_no_addr;
    for (int i = 0; i < CONFIG_BLUEPAD32_MAX_DEVICES; i++) {
        const uni_hid_device_t *d = uni_hid_device_get_instance_for_idx(i);
        if (bd_addr_cmp(d->conn.btaddr, k_no_addr) != 0 && d->conn.state != UNI_BT_CONN_STATE_DEVICE_READY) {
            return true;
        }
    }
    return false;
}

/* A gamepad that reconnects pages us, so listen more often while waiting. */
static void update_page_scan(bool waiting)
{
    if (waiting == s_waiting_for_gamepad) {
        return;
    }
    s_waiting_for_gamepad = waiting;
    if (waiting) {
        s_waiting_since_ms = now_ms();
        gap_set_page_scan_activity(WAITING_PAGE_SCAN_INTERVAL, WAITING_PAGE_SCAN_WINDOW);
    } else if (!s_syncing) { /* The sync window has its own setting. */
        gap_set_page_scan_activity(NORMAL_PAGE_SCAN_INTERVAL, NORMAL_PAGE_SCAN_WINDOW);
    }
}

/* Inquiry for new gamepads only when there is no gamepad and no sync window.
 * Bonded gamepads reconnect by paging us, which needs no inquiry at all. */
static void update_scanning(void)
{
    const gamepad_search_input_t input = {
        .waiting = s_pad == NULL && !s_syncing,
        .known = s_gamepad_known > 0,
        .connecting = gamepad_is_connecting(),
    };
    update_page_scan(input.waiting);
    bool want = gamepad_search_update(&s_search, &input, now_ms());
    if (want == s_scanning) {
        return;
    }
    s_scanning = want;
    if (want) {
        ESP_LOGI(TAG, "Looking for a gamepad (put it in pairing mode, or press its PS/Home button)");
        uni_bt_start_scanning_and_autoconnect_unsafe();
    } else {
        uni_bt_stop_scanning_unsafe();
    }
}

static void try_connect_wii(const char *why)
{
    int64_t now = now_ms();
    if (s_wii_connected || s_syncing || !wiimote_has_paired_host() || wiimote_is_connecting()) {
        return;
    }
    if (s_pad == NULL) {
        /* Paging the Wii without a gamepad would only leave us as its slave. */
        return;
    }
    if (now - s_last_connect_ms < RECONNECT_RETRY_MS) {
        return;
    }
    s_last_connect_ms = now;
    ESP_LOGI(TAG, "Connecting to the Wii (%s)", why);
    wiimote_connect();
}

static void start_sync(void)
{
    ESP_LOGI(TAG, "Sync: press the red SYNC button on the Wii now (%d s)", WIIMOTE_SYNC_WINDOW_MS / 1000);
    s_auto_reconnect_until_ms = -1;
    s_repage_at_ms = -1;
    if (s_wii_connected) {
        s_we_dropped_wii = true;
        wiimote_disconnect();
    }
    wiimote_sync();
}

static void save_gamepad_known(void)
{
    nvs_handle_t nvs;
    if (nvs_open(NVS_NAMESPACE, NVS_READWRITE, &nvs) != ESP_OK) {
        return;
    }
    if (nvs_set_u8(nvs, NVS_KEY_GAMEPAD_KNOWN, s_gamepad_known > 0) == ESP_OK) {
        nvs_commit(nvs);
    }
    nvs_close(nvs);
}

static void forget_everything(void)
{
    ESP_LOGW(TAG, "Forgetting the Wii and all gamepads");
    wiimote_forget_host();
    if (s_pad != NULL) {
        uni_hid_device_disconnect(s_pad);
        uni_hid_device_delete(s_pad);
        s_pad = NULL;
    }
    uni_bt_del_keys_unsafe();
    s_gamepad_known = 0;
    save_gamepad_known();
    update_scanning();
}

/* ----------------------------------------------------- gamepad outputs -- */

static void pad_set_leds(uint8_t mask)
{
    if (s_pad == NULL) {
        return;
    }
    if (s_pad->report_parser.set_player_leds != NULL) {
        s_pad->report_parser.set_player_leds(s_pad, mask & 0x0f);
    } else if (s_pad->report_parser.set_lightbar_color != NULL) {
        /* DualShock 4 and friends: a colour per player (dim when none). */
        static const uint8_t k_colors[5][3] = {
            {0x08, 0x08, 0x08}, {0x00, 0x00, 0xff}, {0xff, 0x00, 0x00}, {0x00, 0xff, 0x00}, {0xff, 0x00, 0xff},
        };
        int player = 0;
        for (int i = 0; i < 4; i++) {
            if (mask & (1u << i)) {
                player = i + 1;
                break;
            }
        }
        s_pad->report_parser.set_lightbar_color(s_pad, k_colors[player][0], k_colors[player][1],
                                                k_colors[player][2]);
    }
}

static void pad_rumble(bool on)
{
    if (s_pad == NULL || s_pad->report_parser.play_dual_rumble == NULL) {
        return;
    }
    if (on) {
        /* The Wii only says on/off. Ask for longer than the refresh period. */
        s_pad->report_parser.play_dual_rumble(s_pad, 0, RUMBLE_REFRESH_MS + 1000, 0x80, 0xff);
    } else {
        s_pad->report_parser.play_dual_rumble(s_pad, 0, 0, 0, 0);
    }
    s_rumble_sent_ms = now_ms();
}

/* -------------------------------------------------- Wiimote callbacks -- */

static void on_wii_connected(void *user)
{
    (void)user;
    s_wii_connected = true;
    if (s_pad == NULL) {
        /* The ESP32 radio cannot reach a gamepad while it is the slave on a
         * Wii link, so never sit on the Wii link without a gamepad. The
         * pairing is stored; the Wii is paged again when a gamepad is ready. */
        ESP_LOGI(TAG, "Wii paired. Releasing it until a gamepad is connected.");
        s_we_dropped_wii = true;
        wiimote_disconnect();
        return;
    }
    if (!wiimote_link_is_master()) {
        /* The Wii paged us (sync). As its slave the ESP32 radio starves the
         * gamepad link, so hang up and page the Wii ourselves: the pager
         * stays master of both links. */
        ESP_LOGI(TAG, "Wii connected with the ESP32 as slave; reconnecting as master.");
        s_we_dropped_wii = true;
        s_repage_at_ms = now_ms() + REPAGE_DELAY_MS;
        wiimote_disconnect();
        return;
    }
    s_auto_reconnect_until_ms = -1;
    s_repage_at_ms = -1;
    ESP_LOGI(TAG, "Wii connected");
}

static void on_wii_disconnected(void *user)
{
    (void)user;
    s_wii_connected = false;
    s_wii_leds = 0;
    if (s_rumble_on) {
        s_rumble_on = false;
        pad_rumble(false);
    }
    pad_set_leds(0);

    uint8_t reason = wiimote_last_disconnect_reason();
    bool ours = s_we_dropped_wii;
    s_we_dropped_wii = false;
    ESP_LOGI(TAG, "Wii disconnected (reason 0x%02x%s)", reason, ours ? ", by us" : "");
    if (ours || s_pad == NULL) {
        return;
    }
    s_wii_drops++;
    /* The Wii hung up while still on (a game or homebrew app starting, the
     * Home menu's "reconnect", radio trouble): come back on our own. 0x15
     * ("powered off") is also what some IOS reloads report. */
    int64_t now = now_ms();
    s_auto_reconnect_until_ms = now + (reason == 0x15 ? AUTO_RECONNECT_POWER_OFF_MS : AUTO_RECONNECT_WINDOW_MS);
    s_auto_next_page_ms = now + AUTO_RECONNECT_FIRST_MS;
}

static void on_wii_leds(uint8_t mask, void *user)
{
    (void)user;
    s_wii_leds = mask;
    ESP_LOGI(TAG, "Wii player LEDs: 0x%x", mask);
    pad_set_leds(mask);
}

static void on_wii_rumble(bool on, void *user)
{
    (void)user;
    if (on == s_rumble_on) {
        return;
    }
    s_rumble_on = on;
    pad_rumble(on);
}

static void on_wii_sync(bool active, void *user)
{
    (void)user;
    s_syncing = active;
    /* Also fires right before `connected` when the Wii paired, so ask the
     * library rather than our own flag. */
    if (!active && !wiimote_is_connected()) {
        ESP_LOGI(TAG, "Sync window closed without a Wii. Press BOOT (or hold Select+Start) to retry.");
    }
    update_scanning();
}

static const wiimote_callbacks_t s_wm_callbacks = {
    .connected = on_wii_connected,
    .disconnected = on_wii_disconnected,
    .leds = on_wii_leds,
    .rumble = on_wii_rumble,
    .sync_changed = on_wii_sync,
};

/* ------------------------------------------------------------- inputs -- */

static void send_buttons(const uni_gamepad_t *gp)
{
    map_inputs(&s_button_map, s_mode, gp, &s_input);
    for (int i = 0; i < WIIMOTE_BUTTON_COUNT; i++) {
        wiimote_set_button((wiimote_button_t)i, s_input.buttons[i]);
    }
    for (int i = 0; i < WIIMOTE_AXIS_COUNT; i++) {
        wiimote_set_axis((wiimote_axis_t)i, s_input.axes[i]);
    }
}

/* Holding a tilt button means steering, however fast. */
static bool gamepad_is_shaken(void)
{
    return motion_is_shaking(&s_motion) && s_input.held_tilt_axis == TILT_AXIS_ALL;
}

static void send_accel(wii_accel_t accel)
{
    const float shake = shake_offset_g(now_ms());
    wii_accel_t nunchuk = {0.0f, 0.0f, 1.0f};

    if (s_mode != CONTROLLER_MODE_CLASSIC && (s_input.shake || gamepad_is_shaken())) {
        accel.x += shake;
        accel.z += shake;
    }
    if (s_input.shake_nunchuk) {
        nunchuk.x += shake;
        nunchuk.z += shake;
    }
    const wii_accel_raw_t remote_raw = accel_to_raw(accel);
    const wii_accel_raw_t nunchuk_raw = accel_to_raw(nunchuk);
    wiimote_set_accel(remote_raw.x, remote_raw.y, remote_raw.z);
    wiimote_set_nunchuk_accel(nunchuk_raw.x, nunchuk_raw.y, nunchuk_raw.z);
}

static void send_pointer(void)
{
    static ir_dot_t s_sent[2];
    ir_dot_t dots[2];
    pointer_to_dots(&s_pointer, s_mode, dots);
    for (int i = 0; i < 2; i++) {
        /* Setting a dot always triggers a report: stay quiet when nothing moved. */
        if (dots[i].x == s_sent[i].x && dots[i].y == s_sent[i].y && dots[i].visible == s_sent[i].visible) {
            continue;
        }
        s_sent[i] = dots[i];
        wiimote_set_ir_dot(i, dots[i].x, dots[i].y, dots[i].visible ? IR_DOT_SIZE : -1);
    }
}

/* Runs on every gamepad report and on every tick: a held stick or shake button
 * keeps moving things even when the gamepad has nothing new to report. */
static void update_motion(const uni_gamepad_t *gp)
{
    const int64_t now_us = esp_timer_get_time();
    float dt_s = (float)(now_us - s_motion_us) / 1e6f;
    s_motion_us = now_us;
    if (dt_s > 0.1f) {
        dt_s = 0.1f;
    }
    wii_accel_t accel = {0.0f, 0.0f, 1.0f};
    if (motion_update(&s_motion, gp, s_tilt_step_deg, dt_s)) {
        const tilt_axis_t axis = s_input.held_tilt_axis != TILT_AXIS_ALL ? s_input.held_tilt_axis : s_tilt_axis;
        const pad_vector_t tilt = motion_tilt(&s_motion, s_mode, axis);
        /* A shake becomes one clean, full gesture, added in send_accel(). With
         * a single axis, no other movement may leak into the tilt either. */
        const bool only_tilt = motion_is_shaking(&s_motion) ||
                               (s_mode == CONTROLLER_MODE_REMOTE && axis != TILT_AXIS_ALL);
        accel = map_accel(s_mode, only_tilt ? tilt : motion_accel(&s_motion, gp, tilt));
    }
    if (s_input.center_pointer) {
        pointer_reset(&s_pointer);
    } else {
        pointer_update(&s_pointer, s_mode, gp, &s_motion, dt_s);
    }
    send_accel(accel);
    send_pointer();
}

static void release_all_inputs(void)
{
    memset(&s_gamepad, 0, sizeof(s_gamepad));
    send_buttons(&s_gamepad);
    update_motion(&s_gamepad);
}

/* -------------------------------------------------------------- modes -- */

static controller_mode_t load_mode(void)
{
    nvs_handle_t nvs;
    uint8_t stored = ADAPTER_DEFAULT_MODE;
    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &nvs) == ESP_OK) {
        nvs_get_u8(nvs, NVS_KEY_MODE, &stored);
        nvs_close(nvs);
    }
    return stored < CONTROLLER_MODE_COUNT ? (controller_mode_t)stored : ADAPTER_DEFAULT_MODE;
}

static void save_mode(controller_mode_t mode)
{
    nvs_handle_t nvs;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &nvs);
    if (err == ESP_OK) {
        err = nvs_set_u8(nvs, NVS_KEY_MODE, (uint8_t)mode);
        if (err == ESP_OK) {
            err = nvs_commit(nvs);
        }
        nvs_close(nvs);
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Could not save the mode: %s", esp_err_to_name(err));
    }
}

static void load_settings(void)
{
    button_map_t stored;
    size_t size = sizeof(stored);
    nvs_handle_t nvs;
    button_map_reset_all(&s_button_map);
    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &nvs) != ESP_OK) {
        return;
    }
    if (nvs_get_blob(nvs, NVS_KEY_BUTTON_MAP, &stored, &size) == ESP_OK && size == sizeof(stored)) {
        s_button_map = stored;
        button_map_repair(&s_button_map);
    }
    uint8_t step;
    if (nvs_get_u8(nvs, NVS_KEY_TILT_STEP, &step) == ESP_OK && step <= TILT_STEP_MAX) {
        s_tilt_step_deg = step;
    }
    uint8_t axis;
    if (nvs_get_u8(nvs, NVS_KEY_TILT_AXIS, &axis) == ESP_OK && axis < TILT_AXIS_COUNT) {
        s_tilt_axis = (tilt_axis_t)axis;
    }
    uint8_t known;
    if (nvs_get_u8(nvs, NVS_KEY_GAMEPAD_KNOWN, &known) == ESP_OK) {
        s_gamepad_known = known != 0;
    }
    nvs_close(nvs);
}

static void save_settings(void)
{
    nvs_handle_t nvs;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &nvs);
    if (err == ESP_OK) {
        err = nvs_set_blob(nvs, NVS_KEY_BUTTON_MAP, &s_button_map, sizeof(s_button_map));
        if (err == ESP_OK) {
            err = nvs_set_u8(nvs, NVS_KEY_TILT_STEP, s_tilt_step_deg);
        }
        if (err == ESP_OK) {
            err = nvs_set_u8(nvs, NVS_KEY_TILT_AXIS, (uint8_t)s_tilt_axis);
        }
        if (err == ESP_OK) {
            err = nvs_commit(nvs);
        }
        nvs_close(nvs);
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Could not save the settings: %s", esp_err_to_name(err));
    }
}

static void switch_mode(controller_mode_t mode)
{
    ESP_LOGI(TAG, "Mode: %s", controller_mode_name(mode));
    s_mode_pulses_left = (int)mode + 1;
    s_next_pulse_ms = now_ms();
    if (mode == s_mode) {
        return;
    }
    s_mode = mode;
    pointer_reset(&s_pointer);
    release_all_inputs();
    /* Unplug first: swapping one extension for another in one go would leave
     * the "extension connected" bit unchanged and the console unaware. */
    wiimote_set_extension(WIIMOTE_EXT_NONE);
    s_plug_extension_at_ms = now_ms() + EXTENSION_SWAP_MS;
    save_mode(mode);
}

/* Returns true while the shortcut is held: its buttons are not for the game. */
static bool handle_mode_shortcut(const uni_gamepad_t *gp)
{
    controller_mode_t wanted;
    if (s_mute_until_release) {
        s_mute_until_release = (gp->misc_buttons & MISC_BUTTON_SELECT) || gp->dpad;
        return s_mute_until_release;
    }
    if (!mode_shortcut(gp, &wanted)) {
        s_mode_combo_since_ms = -1;
        return false;
    }
    if (s_mode_combo_since_ms < 0 || wanted != s_mode_wanted) {
        s_mode_wanted = wanted;
        s_mode_combo_since_ms = now_ms();
    }
    return true;
}

static void tick_modes(int64_t now)
{
    if (s_mode_combo_since_ms >= 0 && now - s_mode_combo_since_ms >= MODE_COMBO_HOLD_MS) {
        s_mode_combo_since_ms = -1;
        s_mute_until_release = true;
        switch_mode(s_mode_wanted);
    }
    if (s_plug_extension_at_ms >= 0 && now >= s_plug_extension_at_ms) {
        s_plug_extension_at_ms = -1;
        wiimote_set_extension(controller_mode_extension(s_mode));
    }
    if (s_mode_pulses_left > 0 && now >= s_next_pulse_ms) {
        s_mode_pulses_left--;
        s_next_pulse_ms = now + MODE_PULSE_PERIOD_MS;
        if (s_pad != NULL && s_pad->report_parser.play_dual_rumble != NULL) {
            s_pad->report_parser.play_dual_rumble(s_pad, 0, MODE_PULSE_ON_MS, 0x80, 0xff);
        }
    }
}

/* -------------------------------------------------------- phone panel -- */

static uint8_t battery_percent(void)
{
    if (s_pad == NULL || s_gamepad_battery == UNI_CONTROLLER_BATTERY_NOT_AVAILABLE) {
        return ADAPTER_BATTERY_UNKNOWN;
    }
    /* Bluepad32: 1 (empty) .. 251 and up (full). */
    const int percent = (s_gamepad_battery - 1) * 100 / 250;
    return (uint8_t)(percent > 100 ? 100 : percent);
}

static void measure_timing(int64_t now)
{
    const int64_t elapsed = now - s_timing.since_ms;
    if (elapsed < TIMING_WINDOW_MS) {
        return;
    }
    wiimote_stats_t wii;
    wiimote_take_stats(&wii);
    s_timing.gamepad_rate_hz = (uint16_t)(s_timing.gamepad_reports * 1000 / elapsed);
    s_timing.wii_rate_hz = (uint16_t)(wii.reports * 1000 / elapsed);
    /* Without a button press, keep showing the last measurement. */
    if (wii.button_changes > 0) {
        s_timing.button_delay_us = wii.button_delay_us / wii.button_changes;
        s_timing.button_delay_max_us = wii.button_delay_max_us;
    }
    s_timing.gamepad_reports = 0;
    s_timing.since_ms = now;
}

static void panel_get_status(adapter_status_t *out)
{
    *out = (adapter_status_t){
        .mode = (uint8_t)s_mode,
        .gamepad_connected = s_pad != NULL,
        .wii_connected = s_wii_connected,
        .syncing = s_syncing,
        .battery_percent = battery_percent(),
        .player_leds = s_wii_leds,
        .wii_disconnect_reason = wiimote_last_disconnect_reason(),
        .uptime_s = (uint32_t)(now_ms() / 1000),
        .wii_drops = s_wii_drops,
        .gamepad_drops = s_gamepad_drops,
        .free_heap_kb = (uint16_t)(esp_get_free_heap_size() / 1024),
        .gamepad_rate_hz = s_timing.gamepad_rate_hz,
        .wii_rate_hz = s_timing.wii_rate_hz,
        .button_delay_us = s_timing.button_delay_us,
        .button_delay_max_us = s_timing.button_delay_max_us,
    };
}

static bool panel_set_mode(uint8_t mode)
{
    if (mode >= CONTROLLER_MODE_COUNT) {
        return false;
    }
    switch_mode((controller_mode_t)mode);
    return true;
}

static bool panel_set_button(uint8_t mode, uint8_t button, uint8_t action)
{
    if (!button_map_set(&s_button_map, mode, button, action)) {
        return false;
    }
    /* The next gamepad report already uses it; storing can wait for a pause. */
    s_save_settings_at_ms = now_ms() + SAVE_SETTINGS_DELAY_MS;
    return true;
}

static bool panel_reset_buttons(uint8_t mode)
{
    if (mode >= CONTROLLER_MODE_COUNT) {
        return false;
    }
    button_map_reset(&s_button_map, (controller_mode_t)mode);
    s_save_settings_at_ms = now_ms() + SAVE_SETTINGS_DELAY_MS;
    return true;
}

static bool panel_set_tilt_step(uint8_t degrees)
{
    if (degrees > TILT_STEP_MAX) {
        return false;
    }
    s_tilt_step_deg = degrees;
    s_save_settings_at_ms = now_ms() + SAVE_SETTINGS_DELAY_MS;
    return true;
}

static uint8_t panel_get_tilt_step(void)
{
    return s_tilt_step_deg;
}

static bool panel_set_tilt_axis(uint8_t axis)
{
    if (axis >= TILT_AXIS_COUNT) {
        return false;
    }
    s_tilt_axis = (tilt_axis_t)axis;
    s_save_settings_at_ms = now_ms() + SAVE_SETTINGS_DELAY_MS;
    return true;
}

static uint8_t panel_get_tilt_axis(void)
{
    return (uint8_t)s_tilt_axis;
}

static const button_map_t *panel_get_button_map(void)
{
    return &s_button_map;
}

static const status_service_callbacks_t s_panel_callbacks = {
    .get_status = panel_get_status,
    .set_mode = panel_set_mode,
    .start_sync = start_sync,
    .get_button_map = panel_get_button_map,
    .set_button = panel_set_button,
    .reset_buttons = panel_reset_buttons,
    .get_tilt_step = panel_get_tilt_step,
    .set_tilt_step = panel_set_tilt_step,
    .get_tilt_axis = panel_get_tilt_axis,
    .set_tilt_axis = panel_set_tilt_axis,
};

/* ----------------------------------------------- Bluepad32 callbacks -- */

static void adapter_init(int argc, const char **argv)
{
    (void)argc;
    (void)argv;
    /* Runs after Bluepad32 loaded its properties, before Bluetooth setup. */
    uni_bt_le_set_enabled(ADAPTER_ENABLE_BLE);
}

static void adapter_on_init_complete(void)
{
    /* One physical DualSense = one slot (no virtual touchpad mouse). */
    uni_virtual_device_set_enabled(false);

#if ADAPTER_ENABLE_PANEL && ADAPTER_ENABLE_BLE
    status_service_init(&s_panel_callbacks);
#endif

    if (s_gamepad_known < 0) {
        /* Older firmware did not store it, but it paired the gamepad before the Wii. */
        s_gamepad_known = wiimote_has_paired_host();
    }
    if (wiimote_has_paired_host()) {
        ESP_LOGI(TAG, "Ready. Press PS/Home on your gamepad; the adapter then connects to the Wii.");
    } else {
        /* Pair the gamepad first: connecting to a gamepad is much harder for
         * the ESP32 radio once the Wii link exists. The sync window opens by
         * itself when the gamepad is ready. */
        ESP_LOGI(TAG, "First run: pair the gamepad now; the Wii sync window opens afterwards.");
    }
    update_scanning();
}

static uni_error_t adapter_on_device_discovered(bd_addr_t addr, const char *name, uint16_t cod, uint8_t rssi)
{
    (void)rssi;
    if (s_pad != NULL) {
        return UNI_ERROR_IGNORE_DEVICE;
    }
    /* Keyboards and mice are peripherals too; this adapter wants gamepads. */
    if ((cod & UNI_BT_COD_MINOR_MASK) & UNI_BT_COD_MINOR_KEYBOARD_AND_MICE) {
        ESP_LOGI(TAG, "Ignoring keyboard/mouse %s", name ? name : "");
        return UNI_ERROR_IGNORE_DEVICE;
    }
    if (uni_hid_device_get_instance_for_address(addr) == NULL) {
        /* Found by inquiry, so it is in pairing mode and may have dropped its
         * link key. Pair again instead of trying ours first. */
        gap_drop_link_key_for_bd_addr(addr);
    }
    return UNI_ERROR_SUCCESS;
}

static void adapter_on_device_connected(uni_hid_device_t *d)
{
    ESP_LOGI(TAG, "Gamepad connecting: %s", bd_addr_to_str(d->conn.btaddr));
}

static void adapter_on_device_disconnected(uni_hid_device_t *d)
{
    if (d != s_pad) {
        return;
    }
    ESP_LOGI(TAG, "Gamepad disconnected");
    s_pad = NULL;
    s_gamepad_drops++;
    s_gamepad_battery = UNI_CONTROLLER_BATTERY_NOT_AVAILABLE;
    s_combo_since_ms = -1;
    s_mode_combo_since_ms = -1;
    s_mute_until_release = false;
    s_mode_pulses_left = 0;
    release_all_inputs();
    s_auto_reconnect_until_ms = -1;
    s_repage_at_ms = -1;
    if (s_wii_connected && !wiimote_link_is_master()) {
        /* Only as the Wii's slave would the link block the gamepad from
         * coming back. As master, keep it: dropping a remote mid-game makes
         * some games hang on the "reconnect" screen. Inputs are released,
         * so the Wii simply sees an idle remote until the gamepad returns. */
        ESP_LOGI(TAG, "Releasing the Wii until the gamepad is back");
        s_we_dropped_wii = true;
        wiimote_disconnect();
    } else if (s_wii_connected) {
        ESP_LOGI(TAG, "Keeping the Wii link; waiting for the gamepad to come back");
    }
    update_scanning();
}

static uni_error_t adapter_on_device_ready(uni_hid_device_t *d)
{
    if (s_pad != NULL && s_pad != d) {
        ESP_LOGI(TAG, "Already have a gamepad; rejecting %s", bd_addr_to_str(d->conn.btaddr));
        return UNI_ERROR_IGNORE_DEVICE;
    }
    s_pad = d;
    s_battery_sent = 0;
    ESP_LOGI(TAG, "Gamepad took %lld ms to connect", (long long)(now_ms() - s_waiting_since_ms));
    int8_t known = d->conn.protocol == UNI_BT_CONN_PROTOCOL_BR_EDR;
    if (s_gamepad_known != known) {
        s_gamepad_known = known;
        save_gamepad_known();
    }
    ESP_LOGI(TAG, "Gamepad ready: %s, %s (%s, %s)", d->name, uni_gamepad_get_model_name(d->controller_type),
             bd_addr_to_str(d->conn.btaddr), d->conn.protocol == UNI_BT_CONN_PROTOCOL_BLE ? "BLE" : "Classic");
    if (d->conn.protocol == UNI_BT_CONN_PROTOCOL_BR_EDR) {
        /* Now that Bluepad32 is done with it: ESP32 master, no sniff, short
         * poll interval, so it shares the radio well with the Wii link. */
        wiimote_btstack_tune_link(d->conn.handle, d->conn.btaddr);
    }
    update_scanning();
    pad_set_leds(s_wii_leds);
    if (s_rumble_on) {
        pad_rumble(true);
    }
    s_last_connect_ms = -RECONNECT_RETRY_MS; /* Allow an immediate attempt. */
    if (!wiimote_has_paired_host() && !s_syncing) {
        ESP_LOGI(TAG, "No Wii paired yet: opening the sync window.");
        start_sync();
    } else {
        try_connect_wii("gamepad ready");
    }
    return UNI_ERROR_SUCCESS;
}

static void adapter_on_controller_data(uni_hid_device_t *d, uni_controller_t *ctl)
{
    if (d != s_pad || ctl->klass != UNI_CONTROLLER_CLASS_GAMEPAD) {
        return;
    }
    const uni_gamepad_t *gp = &ctl->gamepad;

    s_timing.gamepad_reports++;
    s_gamepad = *gp;
    s_gamepad_battery = ctl->battery;

    if (ctl->battery != UNI_CONTROLLER_BATTERY_NOT_AVAILABLE && ctl->battery != s_battery_sent) {
        /* Bluepad32 1..251 (DualSense: 10 % steps) -> Wii 0x20..0xC8. The Wii
         * warns below 0x20, so only an empty pad (1) reports low battery. */
        s_battery_sent = ctl->battery;
        wiimote_set_battery(ctl->battery <= 1 ? 0x10 : (uint8_t)(0x20 + (ctl->battery * 0xa8u) / 255u));
    }

    if (handle_mode_shortcut(gp)) {
        static const uni_gamepad_t k_idle;
        send_buttons(&k_idle);
    } else {
        send_buttons(gp);
    }
    update_motion(gp);
    /* Send this report now instead of at the next 5 ms flush. */
    wiimote_send_now();

    /* A bonded remote reconnects when a button is pressed. */
    if (!s_wii_connected && (gp->buttons || gp->misc_buttons || gp->dpad)) {
        try_connect_wii("button press");
    }
}

static const uni_property_t *adapter_get_property(uni_property_idx_t idx)
{
    (void)idx;
    return NULL;
}

static void adapter_on_oob_event(uni_platform_oob_event_t event, void *data)
{
    (void)event;
    (void)data;
}

static struct uni_platform s_platform = {
    .name = "Wii adapter",
    .init = adapter_init,
    .on_init_complete = adapter_on_init_complete,
    .on_device_discovered = adapter_on_device_discovered,
    .on_device_connected = adapter_on_device_connected,
    .on_device_disconnected = adapter_on_device_disconnected,
    .on_device_ready = adapter_on_device_ready,
    .on_oob_event = adapter_on_oob_event,
    .on_controller_data = adapter_on_controller_data,
    .get_property = adapter_get_property,
};

/* ------------------------------------------------------ housekeeping -- */

static void tick(btstack_timer_source_t *ts)
{
    int64_t now = now_ms();

    /* Select + Start held: sync again (e.g. to pair with another Wii). */
    const uint8_t combo = MISC_BUTTON_SELECT | MISC_BUTTON_START;
    if (s_pad != NULL && (s_gamepad.misc_buttons & combo) == combo) {
        if (s_combo_since_ms < 0) {
            s_combo_since_ms = now;
        } else if (now - s_combo_since_ms >= SYNC_COMBO_HOLD_MS && !s_syncing) {
            s_combo_since_ms = now + 60000; /* once per hold */
            start_sync();
        }
    } else {
        s_combo_since_ms = -1;
    }

#if ADAPTER_SYNC_GPIO >= 0
    bool down = gpio_get_level(ADAPTER_SYNC_GPIO) == 0;
    if (down) {
        if (s_boot_down_ms < 0) {
            s_boot_down_ms = now;
            s_boot_long_fired = false;
        } else if (!s_boot_long_fired && now - s_boot_down_ms >= FORGET_HOLD_MS) {
            s_boot_long_fired = true;
            forget_everything();
        }
    } else if (s_boot_down_ms >= 0) {
        if (!s_boot_long_fired && now - s_boot_down_ms >= 50 && !s_syncing) {
            start_sync();
        }
        s_boot_down_ms = -1;
    }
#endif

    if (!s_wii_connected && s_pad != NULL) {
        if (s_repage_at_ms >= 0 && now >= s_repage_at_ms) {
            s_repage_at_ms = -1;
            s_last_connect_ms = -RECONNECT_RETRY_MS;
            try_connect_wii("as master");
        } else if (s_auto_reconnect_until_ms >= 0) {
            if (now >= s_auto_reconnect_until_ms) {
                s_auto_reconnect_until_ms = -1;
                ESP_LOGI(TAG, "Wii did not come back. Press a gamepad button to retry.");
            } else if (wiimote_is_connecting()) {
                s_auto_next_page_ms = now + AUTO_RECONNECT_GAP_MS;
            } else if (now >= s_auto_next_page_ms) {
                /* Page again as soon as the last page ended: the Wii
                 * page-scans again within a second or two of a reload. */
                s_last_connect_ms = -RECONNECT_RETRY_MS;
                try_connect_wii("auto-reconnect");
            }
        }
    }

    if (s_rumble_on && now - s_rumble_sent_ms >= RUMBLE_REFRESH_MS) {
        pad_rumble(true);
    }

    update_scanning();
    tick_modes(now);
    if (s_save_settings_at_ms >= 0 && now >= s_save_settings_at_ms) {
        s_save_settings_at_ms = -1;
        save_settings();
    }
#if ADAPTER_ENABLE_PANEL && ADAPTER_ENABLE_BLE
    measure_timing(now);
    status_service_tick(now);
#endif
    if (s_pad != NULL) {
        update_motion(&s_gamepad);
    }

    btstack_run_loop_set_timer(ts, TICK_MS);
    btstack_run_loop_add_timer(ts);
}

/* ---------------------------------------------------------------- main -- */

int app_main(void)
{
#ifdef CONFIG_ESP_CONSOLE_UART
#ifndef CONFIG_BLUEPAD32_USB_CONSOLE_ENABLE
    btstack_stdio_init();
#endif
#endif

#if ADAPTER_SYNC_GPIO >= 0
    gpio_config_t io = {
        .pin_bit_mask = 1ULL << ADAPTER_SYNC_GPIO,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&io);
#endif

    /* 1. BTstack with the ESP32 VHCI controller (also sets up NVS + TLV). */
    btstack_init();

    /* 2. WiimoteAnything before Bluepad32, so it sees the console first.
     *    Non-console traffic on the HID PSMs goes to Bluepad32. */
    wiimote_btstack_set_fallback_handler(uni_bt_packet_handler);
    s_mode = load_mode();
    load_settings();
    ESP_LOGI(TAG, "Mode: %s", controller_mode_name(s_mode));
    const wiimote_config_t wm_cfg = {
        .extension = controller_mode_extension(s_mode),
        .battery = 0xC0,
        .callbacks = &s_wm_callbacks,
        .external_stack = true,
    };
    ESP_ERROR_CHECK(wiimote_init(&wm_cfg));

    /* 3. Bluepad32 (powers the controller on). */
    uni_platform_set_custom(&s_platform);
    uni_init(0, NULL);

    btstack_run_loop_set_timer_handler(&s_tick, tick);
    btstack_run_loop_set_timer(&s_tick, TICK_MS);
    btstack_run_loop_add_timer(&s_tick);

    /* 4. Does not return. */
    btstack_run_loop_execute();
    return 0;
}
