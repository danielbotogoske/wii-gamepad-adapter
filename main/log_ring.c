/* SPDX-License-Identifier: MIT */
#include "session_log.h"

#include <string.h>

void log_ring_append(log_ring_t *ring, const char *text, size_t length)
{
    for (size_t i = 0; i < length; i++) {
        ring->text[ring->next] = text[i];
        ring->next = (ring->next + 1) % SESSION_LOG_SIZE;
    }
    ring->length = ring->length + length > SESSION_LOG_SIZE ? SESSION_LOG_SIZE : ring->length + length;
}

size_t log_ring_copy(const log_ring_t *ring, char out[SESSION_LOG_SIZE])
{
    const size_t oldest = (ring->next + SESSION_LOG_SIZE - ring->length) % SESSION_LOG_SIZE;
    for (size_t i = 0; i < ring->length; i++) {
        out[i] = ring->text[(oldest + i) % SESSION_LOG_SIZE];
    }
    if (ring->length < SESSION_LOG_SIZE) {
        return ring->length;
    }
    /* The oldest line has lost its beginning. */
    const char *line_end = memchr(out, '\n', ring->length);
    if (line_end == NULL) {
        return 0;
    }
    const size_t cut = (size_t)(line_end - out) + 1;
    memmove(out, out + cut, ring->length - cut);
    return ring->length - cut;
}
