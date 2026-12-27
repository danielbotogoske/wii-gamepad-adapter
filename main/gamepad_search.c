/* SPDX-License-Identifier: MIT */
#include "gamepad_search.h"

#include <string.h>

bool gamepad_search_update(gamepad_search_t *search, const gamepad_search_input_t *input, int64_t now_ms)
{
    if (!input->waiting) {
        *search = (gamepad_search_t){0};
        return false;
    }
    if (!search->waiting) {
        search->waiting = true;
        search->inquiring = false;
        search->phase_until_ms = now_ms + SEARCH_FIRST_LISTEN_MS;
    }
    if (input->connecting && !search->connecting) {
        search->connecting_until_ms = now_ms + SEARCH_CONNECTING_MS;
    }
    search->connecting = input->connecting;
    if (search->connecting && now_ms < search->connecting_until_ms) {
        return false;
    }
    if (!input->known) {
        return true;
    }
    if (now_ms >= search->phase_until_ms) {
        search->inquiring = !search->inquiring;
        search->phase_until_ms = now_ms + (search->inquiring ? SEARCH_INQUIRY_MS : SEARCH_LISTEN_MS);
    }
    return search->inquiring;
}

static failing_gamepad_t *find_failing(failing_gamepads_t *list, const uint8_t address[6])
{
    for (int i = 0; i < FAILING_GAMEPADS; i++) {
        failing_gamepad_t *entry = &list->entries[i];
        if (entry->attempts > 0 && memcmp(entry->address, address, sizeof(entry->address)) == 0) {
            return entry;
        }
    }
    return NULL;
}

/* A free entry, or else the one that was tried the longest ago. */
static failing_gamepad_t *replaceable_entry(failing_gamepads_t *list)
{
    failing_gamepad_t *oldest = &list->entries[0];
    for (int i = 0; i < FAILING_GAMEPADS; i++) {
        failing_gamepad_t *entry = &list->entries[i];
        if (entry->attempts == 0) {
            return entry;
        }
        if (entry->last_attempt_ms < oldest->last_attempt_ms) {
            oldest = entry;
        }
    }
    return oldest;
}

bool failing_gamepads_may_try(failing_gamepads_t *list, const uint8_t address[6], int64_t now_ms)
{
    failing_gamepad_t *entry = find_failing(list, address);
    if (entry == NULL) {
        entry = replaceable_entry(list);
        memcpy(entry->address, address, sizeof(entry->address));
        entry->attempts = 0;
    } else if (now_ms - entry->last_attempt_ms >= FAILING_IGNORE_MS) {
        entry->attempts = 0;
    } else if (entry->attempts >= FAILING_ATTEMPTS) {
        return false;
    }
    entry->attempts++;
    entry->last_attempt_ms = now_ms;
    return true;
}

void failing_gamepads_forget(failing_gamepads_t *list, const uint8_t address[6])
{
    failing_gamepad_t *entry = find_failing(list, address);
    if (entry != NULL) {
        *entry = (failing_gamepad_t){0};
    }
}
