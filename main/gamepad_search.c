/* SPDX-License-Identifier: MIT */
#include "gamepad_search.h"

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
