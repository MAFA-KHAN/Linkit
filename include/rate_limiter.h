#ifndef LINKIT_RATE_LIMITER_H
#define LINKIT_RATE_LIMITER_H

#include "queue.h"
#include <time.h>

typedef struct {
    double tokens;
    struct timespec last_refill;
    int initialized;
} ClientBucket;

typedef struct {
    ClientBucket *buckets;
    int max_clients;
    int capacity;
    int refill_rate;
    int rr_cursor;
    unsigned long long token_wait_events;
} RateLimiter;

int rate_limiter_init(RateLimiter *rl, int max_clients, int capacity, int refill_rate);
void rate_limiter_destroy(RateLimiter *rl);
void rate_limiter_reset_client(RateLimiter *rl, int client_id);
int rate_limiter_select_client(RateLimiter *rl, const QueueSystem *qs,
                               struct timespec now, long *wait_ns_out);

#endif /* LINKIT_RATE_LIMITER_H */
