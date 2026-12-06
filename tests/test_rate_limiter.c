#include "rate_limiter.h"
#include "scheduler.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static void sleep_ms(long ms) {
    struct timespec ts;
    ts.tv_sec = ms / 1000L;
    ts.tv_nsec = (ms % 1000L) * 1000000L;
    nanosleep(&ts, NULL);
}

static void test_token_bucket_burst_and_isolation(void) {
    QueueSystem qs;
    RateLimiter rl;
    assert(queue_system_init(&qs, 2, 10, 20) == LINKIT_OK);
    /* capacity=2, refill=5 tokens/sec */
    assert(rate_limiter_init(&rl, 2, 2, 5) == LINKIT_OK);

    QueueDropReason r = DROP_NONE;
    for (int i = 0; i < 4; i++) {
        assert(queue_enqueue(&qs, 0, &(Message){.message_id = (unsigned long long)(1 + i)}, &r) ==
               LINKIT_OK);
    }
    assert(queue_enqueue(&qs, 1, &(Message){.message_id = 100}, &r) == LINKIT_OK);

    struct timespec t0;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    long wait_ns = 0;

    /* First 2 from client 0 succeed (capacity = 2), plus 1 from client 1 */
    assert(rate_limiter_select_client(&rl, &qs, t0, &wait_ns) == 0);
    Message out;
    pthread_mutex_lock(&qs.lock);
    assert(queue_pop_client_locked(&qs, 0, &out) == LINKIT_OK);
    pthread_mutex_unlock(&qs.lock);

    /* Client 1 still has tokens and MUST progress even if Client 0 runs low */
    assert(rate_limiter_select_client(&rl, &qs, t0, &wait_ns) == 1);
    pthread_mutex_lock(&qs.lock);
    assert(queue_pop_client_locked(&qs, 1, &out) == LINKIT_OK);
    pthread_mutex_unlock(&qs.lock);
    assert(out.message_id == 100);

    /* Client 0 consumes its 2nd token */
    assert(rate_limiter_select_client(&rl, &qs, t0, &wait_ns) == 0);
    pthread_mutex_lock(&qs.lock);
    assert(queue_pop_client_locked(&qs, 0, &out) == LINKIT_OK);
    pthread_mutex_unlock(&qs.lock);

    /* Client 0 now has 0 tokens -> must wait (not dropped!) */
    assert(rate_limiter_select_client(&rl, &qs, t0, &wait_ns) == -1);
    assert(wait_ns > 0);
    assert(rl.token_wait_events == 1);

    /* Advance monotonic time by 250ms => 5 * 0.25 = 1.25 tokens refilled */
    struct timespec t1 = t0;
    t1.tv_nsec += 250000000L;
    if (t1.tv_nsec >= 1000000000L) {
        t1.tv_sec += 1;
        t1.tv_nsec -= 1000000000L;
    }
    assert(rate_limiter_select_client(&rl, &qs, t1, &wait_ns) == 0);

    rate_limiter_destroy(&rl);
    queue_system_destroy(&qs);
    printf("[PASS] test_token_bucket_burst_and_isolation\n");
}

static void test_scheduler_token_bucket_waits_for_refill(void) {
    QueueSystem qs;
    Scheduler sched;
    assert(queue_system_init(&qs, 2, 10, 20) == LINKIT_OK);
    /* capacity=1, refill=10 tokens/sec (~100ms per refill) */
    assert(scheduler_init(&sched, 2, POLICY_TOKEN_BUCKET, 1, 10) == LINKIT_OK);

    QueueDropReason r = DROP_NONE;
    assert(queue_enqueue(&qs, 0, &(Message){.message_id = 1}, &r) == LINKIT_OK);
    assert(queue_enqueue(&qs, 0, &(Message){.message_id = 2}, &r) == LINKIT_OK);

    struct timespec t_start, t_end;
    clock_gettime(CLOCK_MONOTONIC, &t_start);

    Message m1, m2;
    assert(scheduler_pop_next(&sched, &qs, &m1) == LINKIT_OK);
    assert(m1.message_id == 1);
    assert(scheduler_pop_next(&sched, &qs, &m2) == LINKIT_OK);
    assert(m2.message_id == 2);

    clock_gettime(CLOCK_MONOTONIC, &t_end);
    double elapsed_ms = (double)(t_end.tv_sec - t_start.tv_sec) * 1000.0 +
                        (double)(t_end.tv_nsec - t_start.tv_nsec) / 1000000.0;
    /* Second message had to wait ~100ms for token refill */
    assert(elapsed_ms >= 75.0);
    sleep_ms(1);

    scheduler_destroy(&sched);
    queue_system_destroy(&qs);
    printf("[PASS] test_scheduler_token_bucket_waits_for_refill\n");
}

int main(void) {
    test_token_bucket_burst_and_isolation();
    test_scheduler_token_bucket_waits_for_refill();
    printf("All rate limiter (Token Bucket) tests passed.\n");
    return 0;
}
