#include "rate_limiter.h"

#include <stdlib.h>
#include <string.h>

int rate_limiter_init(RateLimiter *rl, int max_clients, int capacity, int refill_rate) {
    if (rl == NULL || max_clients <= 0 || capacity <= 0 || refill_rate <= 0) {
        return LINKIT_ERR_INVALID;
    }
    memset(rl, 0, sizeof(*rl));
    rl->buckets = calloc((size_t)max_clients, sizeof(ClientBucket));
    if (rl->buckets == NULL) {
        return LINKIT_ERR_MEMORY;
    }
    rl->max_clients = max_clients;
    rl->capacity = capacity;
    rl->refill_rate = refill_rate;
    rl->rr_cursor = -1;
    return LINKIT_OK;
}

void rate_limiter_destroy(RateLimiter *rl) {
    if (rl == NULL) {
        return;
    }
    free(rl->buckets);
    rl->buckets = NULL;
    rl->max_clients = 0;
}

void rate_limiter_reset_client(RateLimiter *rl, int client_id) {
    if (rl == NULL || rl->buckets == NULL || client_id < 0 ||
        client_id >= rl->max_clients) {
        return;
    }
    rl->buckets[client_id].tokens = (double)rl->capacity;
    clock_gettime(CLOCK_MONOTONIC, &rl->buckets[client_id].last_refill);
    rl->buckets[client_id].initialized = 1;
}

static void refill_bucket(ClientBucket *b, int capacity, int refill_rate,
                          struct timespec now) {
    if (!b->initialized) {
        b->tokens = (double)capacity;
        b->last_refill = now;
        b->initialized = 1;
        return;
    }
    double elapsed = (double)(now.tv_sec - b->last_refill.tv_sec) +
                     (double)(now.tv_nsec - b->last_refill.tv_nsec) * 1e-9;
    if (elapsed > 0.0) {
        b->tokens += elapsed * (double)refill_rate;
        if (b->tokens > (double)capacity) {
            b->tokens = (double)capacity;
        }
        b->last_refill = now;
    }
}

int rate_limiter_select_client(RateLimiter *rl, const QueueSystem *qs,
                               struct timespec now, long *wait_ns_out) {
    if (wait_ns_out != NULL) {
        *wait_ns_out = 0;
    }
    if (rl == NULL || rl->buckets == NULL || qs == NULL || qs->max_clients <= 0) {
        return -1;
    }

    int start = (rl->rr_cursor + 1) % qs->max_clients;
    double min_missing_tokens = -1.0;

    for (int offset = 0; offset < qs->max_clients; offset++) {
        int idx = (start + offset) % qs->max_clients;
        if (qs->client_queues[idx].count <= 0) {
            continue;
        }
        ClientBucket *b = &rl->buckets[idx];
        refill_bucket(b, rl->capacity, rl->refill_rate, now);

        if (b->tokens >= 1.0) {
            b->tokens -= 1.0;
            rl->rr_cursor = idx;
            return idx;
        }

        double missing = 1.0 - b->tokens;
        if (min_missing_tokens < 0.0 || missing < min_missing_tokens) {
            min_missing_tokens = missing;
        }
    }

    if (min_missing_tokens > 0.0) {
        rl->token_wait_events++;
        double wait_sec = min_missing_tokens / (double)rl->refill_rate;
        long wait_ns = (long)(wait_sec * 1e9) + 1000000L;
        if (wait_ns < 1000000L) {
            wait_ns = 1000000L;
        }
        if (wait_ns_out != NULL) {
            *wait_ns_out = wait_ns;
        }
    }
    return -1;
}
