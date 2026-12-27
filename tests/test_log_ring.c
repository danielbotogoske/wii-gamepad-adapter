/* SPDX-License-Identifier: MIT */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "session_log.h"

int main(void)
{
    static log_ring_t ring;
    static char out[SESSION_LOG_SIZE];

    assert(log_ring_copy(&ring, out) == 0);
    log_ring_append(&ring, "one\ntwo\n", 8);
    assert(log_ring_copy(&ring, out) == 8 && memcmp(out, "one\ntwo\n", 8) == 0);

    /* Past the end: the newest lines stay, and the first one is whole. */
    char line[32];
    for (int i = 0; i < 1000; i++) {
        const int length = snprintf(line, sizeof(line), "line %d\n", i);
        log_ring_append(&ring, line, (size_t)length);
    }
    const size_t length = log_ring_copy(&ring, out);
    assert(length > SESSION_LOG_SIZE - 16 && length < SESSION_LOG_SIZE);
    assert(memcmp(out, "line ", 5) == 0);
    assert(memcmp(out + length - 9, "line 999\n", 9) == 0);

    /* One endless line: nothing whole to show. */
    static char endless[SESSION_LOG_SIZE * 2];
    memset(endless, 'x', sizeof(endless));
    log_ring_append(&ring, endless, sizeof(endless));
    assert(log_ring_copy(&ring, out) == 0);

    puts("all log ring tests passed");
    return 0;
}
