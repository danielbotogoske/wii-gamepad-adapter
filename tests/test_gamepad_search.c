/* SPDX-License-Identifier: MIT */
#include <stdio.h>

#include "gamepad_search.h"

static int g_fails;

#define CHECK(cond) \
    do { \
        if (!(cond)) { \
            printf("%s:%d: %s\n", __func__, __LINE__, #cond); \
            g_fails++; \
        } \
    } while (0)

static const gamepad_search_input_t k_known = {.waiting = true, .known = true};
static const gamepad_search_input_t k_unknown = {.waiting = true};

static void test_new_gamepad_is_searched_at_once(void)
{
    gamepad_search_t search = {0};
    CHECK(gamepad_search_update(&search, &k_unknown, 0));
    CHECK(gamepad_search_update(&search, &k_unknown, 60000));
}

static void test_known_gamepad_is_listened_for_first(void)
{
    gamepad_search_t search = {0};
    int64_t inquiring_ms = 0;
    int64_t first_inquiry_ms = -1;
    for (int64_t now = 0; now < 120000; now += 20) {
        if (gamepad_search_update(&search, &k_known, now)) {
            inquiring_ms += 20;
            first_inquiry_ms = first_inquiry_ms < 0 ? now : first_inquiry_ms;
        }
    }
    CHECK(first_inquiry_ms == SEARCH_FIRST_LISTEN_MS);
    CHECK(inquiring_ms > 40000 && inquiring_ms < 60000);
}

static void test_inquiry_pauses_while_connecting(void)
{
    gamepad_search_t search = {0};
    gamepad_search_input_t connecting = k_unknown;
    connecting.connecting = true;
    CHECK(gamepad_search_update(&search, &k_unknown, 0));
    CHECK(!gamepad_search_update(&search, &connecting, 1000));
    CHECK(!gamepad_search_update(&search, &connecting, 1000 + SEARCH_CONNECTING_MS - 1));
    CHECK(gamepad_search_update(&search, &connecting, 1000 + SEARCH_CONNECTING_MS));
    CHECK(gamepad_search_update(&search, &k_unknown, 20000));
    CHECK(!gamepad_search_update(&search, &connecting, 21000));
}

static void test_nothing_runs_with_a_gamepad(void)
{
    gamepad_search_t search = {0};
    const gamepad_search_input_t connected = {.known = true};
    CHECK(!gamepad_search_update(&search, &connected, 0));
    /* Listens first again after the gamepad is lost. */
    CHECK(!gamepad_search_update(&search, &k_known, 50000));
    CHECK(!gamepad_search_update(&search, &k_known, 50000 + SEARCH_FIRST_LISTEN_MS - 1));
    CHECK(gamepad_search_update(&search, &k_known, 50000 + SEARCH_FIRST_LISTEN_MS));
}

static void test_failing_gamepad_is_left_alone(void)
{
    const uint8_t stranger[6] = {1, 2, 3, 4, 5, 6};
    const uint8_t mine[6] = {1, 2, 3, 4, 5, 7};
    failing_gamepads_t list = {0};
    CHECK(failing_gamepads_may_try(&list, stranger, 1000));
    CHECK(failing_gamepads_may_try(&list, stranger, 21000));
    CHECK(!failing_gamepads_may_try(&list, stranger, 41000));
    CHECK(failing_gamepads_may_try(&list, mine, 41000));
    CHECK(failing_gamepads_may_try(&list, stranger, 21000 + FAILING_IGNORE_MS));

    /* One that connects starts afresh. */
    CHECK(failing_gamepads_may_try(&list, mine, 42000));
    failing_gamepads_forget(&list, mine);
    CHECK(failing_gamepads_may_try(&list, mine, 43000));

    /* More strangers than entries: the oldest one makes room. */
    for (uint8_t i = 0; i < 10; i++) {
        const uint8_t other[6] = {9, i};
        CHECK(failing_gamepads_may_try(&list, other, 50000 + i));
    }
}

int main(void)
{
    test_failing_gamepad_is_left_alone();
    test_new_gamepad_is_searched_at_once();
    test_known_gamepad_is_listened_for_first();
    test_inquiry_pauses_while_connecting();
    test_nothing_runs_with_a_gamepad();
    printf(g_fails ? "%d checks failed\n" : "all gamepad search tests passed\n", g_fails);
    return g_fails != 0;
}
