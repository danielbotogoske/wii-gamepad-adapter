/* SPDX-License-Identifier: MIT */
/*
 * Keeps the last log lines in flash, so that what happened next to the Wii can
 * be read later on a PC: they are printed at the next start, as "log: ...".
 */
#ifndef SESSION_LOG_H
#define SESSION_LOG_H

#include <stddef.h>

#define SESSION_LOG_SIZE 3072

/** Prints what the last session stored and starts to collect. Call after nvs_flash_init(). */
void session_log_start(void);

/** Writing to flash halts the radio code for some milliseconds: only when something went wrong. */
void session_log_save(void);

/* The buffer itself, without ESP-IDF. */
typedef struct {
    char text[SESSION_LOG_SIZE];
    size_t next;   /**< Where the next byte goes. */
    size_t length; /**< Up to SESSION_LOG_SIZE; then the oldest bytes are overwritten. */
} log_ring_t;

void log_ring_append(log_ring_t *ring, const char *text, size_t length);
/** Whole lines only, oldest first. Returns the length, without a terminator. */
size_t log_ring_copy(const log_ring_t *ring, char out[SESSION_LOG_SIZE]);

#endif
