/* SPDX-License-Identifier: MIT */
#include "settings_store.h"

#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "nvs.h"

#define NVS_NAMESPACE "wii_adapter"
#define KEY_ACTIVE_PROFILE "active"
#define KEY_COLORS "colors"
#define KEY_BRIGHTNESS "brightness"
#define KEY_VOICE_VOLUME "voice"
#define KEY_GAMEPAD_KNOWN "pad_known"
#define KEY_LOG "log"
/* "radio" held a queue limit by default, which held the reports back. */
#define KEY_RADIO_TIMING "radio2"
/* Profiles of older firmware end after the buttons. */
#define OLDEST_PROFILE_SIZE offsetof(profile_t, pointer_source)
/* Written before there were profiles. */
#define KEY_OLD_MODE "mode"
#define KEY_OLD_BUTTON_MAP "buttons"
#define KEY_OLD_TILT_STEP "tilt_step"

static const char *TAG = "settings";

typedef struct {
    char text[NVS_KEY_NAME_MAX_SIZE];
} nvs_key_t;

static nvs_key_t profile_key(uint8_t slot)
{
    nvs_key_t key;
    snprintf(key.text, sizeof(key.text), "profile%u", slot);
    return key;
}

/* Fills what an older, shorter blob does not have with zeros. */
static bool load_blob(const char *key, void *out, size_t oldest_size, size_t size)
{
    nvs_handle_t nvs;
    size_t stored_size = 0;
    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &nvs) != ESP_OK) {
        return false;
    }
    const esp_err_t err = nvs_get_blob(nvs, key, NULL, &stored_size);
    bool loaded = err == ESP_OK && stored_size >= oldest_size && stored_size <= size;
    if (loaded) {
        memset(out, 0, size);
        loaded = nvs_get_blob(nvs, key, out, &stored_size) == ESP_OK;
    }
    nvs_close(nvs);
    return loaded;
}

static uint8_t load_byte(const char *key, uint8_t missing)
{
    nvs_handle_t nvs;
    uint8_t value = missing;
    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &nvs) == ESP_OK) {
        nvs_get_u8(nvs, key, &value);
        nvs_close(nvs);
    }
    return value;
}

/* data = NULL erases the key. */
static void save_blob(const char *key, const void *data, size_t size)
{
    nvs_handle_t nvs;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &nvs);
    if (err == ESP_OK) {
        err = data != NULL ? nvs_set_blob(nvs, key, data, size) : nvs_erase_key(nvs, key);
        if (err == ESP_OK) {
            err = nvs_commit(nvs);
        }
        nvs_close(nvs);
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Could not save %s: %s", key, esp_err_to_name(err));
    }
}

static void save_byte(const char *key, uint8_t value)
{
    nvs_handle_t nvs;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &nvs);
    if (err == ESP_OK) {
        err = nvs_set_u8(nvs, key, value);
        if (err == ESP_OK) {
            err = nvs_commit(nvs);
        }
        nvs_close(nvs);
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Could not save %s: %s", key, esp_err_to_name(err));
    }
}

static void load_old_settings(profile_t *out)
{
    button_map_t buttons;
    profile_reset(out);
    out->mode = load_byte(KEY_OLD_MODE, out->mode);
    out->tilt_step_deg = load_byte(KEY_OLD_TILT_STEP, out->tilt_step_deg);
    if (load_blob(KEY_OLD_BUTTON_MAP, &buttons, sizeof(buttons), sizeof(buttons))) {
        out->buttons = buttons;
    }
    profile_repair(out);
}

bool settings_load_profile(uint8_t slot, profile_t *out)
{
    profile_t stored;
    if (!load_blob(profile_key(slot).text, &stored, OLDEST_PROFILE_SIZE, sizeof(stored))) {
        return false;
    }
    profile_repair(&stored);
    *out = stored;
    return true;
}

void settings_load_profiles(profile_list_t *list, profile_t *active)
{
    profile_t profile;
    memset(list, 0, sizeof(*list));
    if (!settings_load_profile(0, &profile)) {
        load_old_settings(&profile);
        settings_save_profile(0, &profile);
    }
    *active = profile;
    memcpy(list->names[0], profile.name, PROFILE_NAME_SIZE);

    const uint8_t wanted = load_byte(KEY_ACTIVE_PROFILE, 0);
    for (uint8_t slot = 1; slot < PROFILE_COUNT; slot++) {
        if (!settings_load_profile(slot, &profile)) {
            continue;
        }
        memcpy(list->names[slot], profile.name, PROFILE_NAME_SIZE);
        if (slot == wanted) {
            list->active = slot;
            *active = profile;
        }
    }
}

void settings_save_profile(uint8_t slot, const profile_t *profile)
{
    save_blob(profile_key(slot).text, profile, sizeof(*profile));
}

void settings_erase_profile(uint8_t slot)
{
    save_blob(profile_key(slot).text, NULL, 0);
}

void settings_save_active_slot(uint8_t slot)
{
    save_byte(KEY_ACTIVE_PROFILE, slot);
}

void settings_load_colors(light_color_t colors[CONTROLLER_MODE_COUNT])
{
    light_color_t stored[CONTROLLER_MODE_COUNT];
    if (load_blob(KEY_COLORS, stored, sizeof(stored), sizeof(stored))) {
        memcpy(colors, stored, sizeof(stored));
    }
}

void settings_save_colors(const light_color_t colors[CONTROLLER_MODE_COUNT])
{
    save_blob(KEY_COLORS, colors, sizeof(light_color_t) * CONTROLLER_MODE_COUNT);
}

uint8_t settings_load_brightness(void)
{
    const uint8_t percent = load_byte(KEY_BRIGHTNESS, LIGHT_BRIGHTNESS_MAX);
    return percent <= LIGHT_BRIGHTNESS_MAX ? percent : LIGHT_BRIGHTNESS_MAX;
}

void settings_save_brightness(uint8_t percent)
{
    save_byte(KEY_BRIGHTNESS, percent);
}

uint8_t settings_load_voice_volume(uint8_t missing)
{
    return load_byte(KEY_VOICE_VOLUME, missing);
}

void settings_save_voice_volume(uint8_t percent)
{
    save_byte(KEY_VOICE_VOLUME, percent);
}

bool radio_timing_is_valid(radio_timing_t timing)
{
    /* Slower than 10 ms and frames of the game would pass without a report. */
    return timing.wii_period_ms >= 5 && timing.wii_period_ms <= 10 && timing.wii_queue <= 8 &&
           timing.gamepad_period_ms >= 1 && timing.gamepad_period_ms <= 20;
}

radio_timing_t settings_load_radio_timing(void)
{
    radio_timing_t stored;
    const bool usable = load_blob(KEY_RADIO_TIMING, &stored, sizeof(stored), sizeof(stored)) &&
                        radio_timing_is_valid(stored);
    return usable ? stored : RADIO_TIMING_DEFAULT;
}

void settings_save_radio_timing(radio_timing_t timing)
{
    save_blob(KEY_RADIO_TIMING, &timing, sizeof(timing));
}

int8_t settings_load_gamepad_known(void)
{
    const uint8_t known = load_byte(KEY_GAMEPAD_KNOWN, UINT8_MAX);
    return known == UINT8_MAX ? -1 : known != 0;
}

void settings_save_gamepad_known(bool known)
{
    save_byte(KEY_GAMEPAD_KNOWN, known);
}

size_t settings_load_log(char *out, size_t size)
{
    nvs_handle_t nvs;
    size_t length = size;
    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &nvs) != ESP_OK) {
        return 0;
    }
    if (nvs_get_blob(nvs, KEY_LOG, out, &length) != ESP_OK) {
        length = 0;
    }
    nvs_close(nvs);
    return length;
}

void settings_save_log(const char *text, size_t length)
{
    if (length > 0) {
        save_blob(KEY_LOG, text, length);
    }
}
