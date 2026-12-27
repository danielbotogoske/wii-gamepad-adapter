/* SPDX-License-Identifier: MIT */
#include "voice.h"

#include <btstack.h>
#include <parser/uni_hid_parser_ds4.h>

#include "esp_log.h"
#include "esp_timer.h"

#define SPEAKER_VOLUME_MAX 79
#define REPORT_PERIOD_US (UNI_DS4_SPEAKER_FRAMES * 4000)
/* Sent ahead, so that the gamepad's small buffer rides out a busy radio. */
#define LEAD_REPORTS 3
/* More than this in the ESP32's queue would only hold up the Wii's reports. */
#define MAX_QUEUED_REPORTS 6
/* Too far behind to be understood: give the radio back to the game. */
#define MAX_LATE_REPORTS 12
#define POLL_MS 4
/* The last reports are still in the gamepad's buffer when we sent them. */
#define PLAY_OUT_US 150000

static const char *TAG = "voice";

#define DECLARE_CLIP(name)                                                    \
    extern const uint8_t name##_start[] asm("_binary_" #name "_sbc_start"); \
    extern const uint8_t name##_end[] asm("_binary_" #name "_sbc_end")
DECLARE_CLIP(wii_remote);
DECLARE_CLIP(classic);
DECLARE_CLIP(nunchuk);
DECLARE_CLIP(connected);
DECLARE_CLIP(disconnected);

typedef struct {
    const char *name;
    const uint8_t *start;
    const uint8_t *end;
} clip_t;

static const clip_t k_clips[VOICE_CLIP_COUNT] = {
    [VOICE_CLIP_WII_REMOTE] = {"wii remote", wii_remote_start, wii_remote_end},
    [VOICE_CLIP_CLASSIC] = {"classic", classic_start, classic_end},
    [VOICE_CLIP_NUNCHUK] = {"nunchuk", nunchuk_start, nunchuk_end},
    [VOICE_CLIP_CONNECTED] = {"connected", connected_start, connected_end},
    [VOICE_CLIP_DISCONNECTED] = {"disconnected", disconnected_start, disconnected_end},
};

static btstack_timer_source_t s_timer;
static struct {
    uni_hid_device_t *device; /* NULL while silent. */
    const clip_t *clip;
    int reports;
    int sent;
    int most_late;
    int64_t start_us;
} s_speech;

static uint8_t queued_reports(void)
{
    const hci_connection_t *link = hci_connection_for_handle(s_speech.device->conn.handle);
    return link != NULL ? (uint8_t)link->num_packets_sent : UINT8_MAX;
}

static bool send_next_report(void)
{
    if (queued_reports() >= MAX_QUEUED_REPORTS) {
        return false;
    }
    const uint8_t *frames = s_speech.clip->start + s_speech.sent * UNI_DS4_SPEAKER_AUDIO_SIZE;
    const uint16_t first_frame = (uint16_t)(s_speech.sent * UNI_DS4_SPEAKER_FRAMES);
    if (!uni_hid_parser_ds4_send_speaker_audio(s_speech.device, first_frame, frames)) {
        return false;
    }
    s_speech.sent++;
    return true;
}

static void finish(const char *how)
{
    ESP_LOGI(TAG, "End of \"%s\": %s, %d of %d reports, up to %d late", s_speech.clip->name, how, s_speech.sent,
             s_speech.reports, s_speech.most_late);
    uni_hid_parser_ds4_set_speaker_volume(s_speech.device, 0);
    s_speech.device = NULL;
}

static void speak(btstack_timer_source_t *timer)
{
    if (s_speech.device == NULL) {
        return;
    }
    const int64_t elapsed_us = esp_timer_get_time() - s_speech.start_us;
    const int played = (int)(elapsed_us / REPORT_PERIOD_US);
    const int wanted = played + LEAD_REPORTS < s_speech.reports ? played + LEAD_REPORTS : s_speech.reports;
    while (s_speech.sent < wanted && send_next_report()) {
    }
    const int late = wanted - s_speech.sent;
    if (late > s_speech.most_late) {
        s_speech.most_late = late;
    }
    if (late > MAX_LATE_REPORTS) {
        finish("radio too busy");
        return;
    }
    if (s_speech.sent == s_speech.reports && elapsed_us >= (int64_t)s_speech.reports * REPORT_PERIOD_US + PLAY_OUT_US) {
        finish("done");
        return;
    }
    btstack_run_loop_set_timer(timer, POLL_MS);
    btstack_run_loop_add_timer(timer);
}

bool voice_is_supported(const uni_hid_device_t *d)
{
    return d != NULL && d->controller_type == CONTROLLER_TYPE_PS4Controller;
}

void voice_say(uni_hid_device_t *d, voice_clip_t clip, uint8_t volume_percent)
{
    if (voice_is_speaking() || clip >= VOICE_CLIP_COUNT || volume_percent == 0 || !voice_is_supported(d)) {
        return;
    }
    const clip_t *said = &k_clips[clip];
    s_speech.device = d;
    s_speech.clip = said;
    s_speech.reports = (int)((said->end - said->start) / UNI_DS4_SPEAKER_AUDIO_SIZE);
    s_speech.sent = 0;
    s_speech.most_late = 0;
    s_speech.start_us = esp_timer_get_time();
    ESP_LOGI(TAG, "Saying \"%s\"", said->name);
    uni_hid_parser_ds4_set_speaker_volume(d, (uint8_t)(volume_percent * SPEAKER_VOLUME_MAX / VOICE_VOLUME_MAX));
    btstack_run_loop_set_timer_handler(&s_timer, speak);
    btstack_run_loop_set_timer(&s_timer, POLL_MS);
    btstack_run_loop_add_timer(&s_timer);
}

bool voice_is_speaking(void)
{
    return s_speech.device != NULL;
}

void voice_abandon(void)
{
    btstack_run_loop_remove_timer(&s_timer);
    s_speech.device = NULL;
}
