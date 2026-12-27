/* SPDX-License-Identifier: MIT */
#include "session_log.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "settings_store.h"

#define LINE_MAX_LENGTH 160

static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static log_ring_t s_ring;
static char s_copy[SESSION_LOG_SIZE];

static int print_and_keep(const char *format, va_list args)
{
    char line[LINE_MAX_LENGTH];
    va_list again;
    va_copy(again, args);
    int length = vsnprintf(line, sizeof(line), format, again);
    va_end(again);
    if (length >= (int)sizeof(line)) {
        length = sizeof(line) - 1;
        line[length - 1] = '\n';
    }
    if (length > 0) {
        portENTER_CRITICAL(&s_lock);
        log_ring_append(&s_ring, line, (size_t)length);
        portEXIT_CRITICAL(&s_lock);
    }
    return vprintf(format, args);
}

static void print_stored(void)
{
    const size_t length = settings_load_log(s_copy, sizeof(s_copy));
    for (size_t start = 0; start < length;) {
        const char *line = s_copy + start;
        const char *end = memchr(line, '\n', length - start);
        const size_t line_length = end != NULL ? (size_t)(end - line) : length - start;
        printf("log: %.*s\n", (int)line_length, line);
        start += line_length + 1;
    }
    printf("log: end, %u bytes\n", (unsigned)length);
}

void session_log_start(void)
{
    print_stored();
    esp_log_set_vprintf(print_and_keep);
}

void session_log_save(void)
{
    portENTER_CRITICAL(&s_lock);
    const size_t length = log_ring_copy(&s_ring, s_copy);
    portEXIT_CRITICAL(&s_lock);
    settings_save_log(s_copy, length);
}
