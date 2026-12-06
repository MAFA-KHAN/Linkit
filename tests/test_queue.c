#include "queue.h"

#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static void sleep_us(long us) {
    struct timespec ts;
    ts.tv_sec = us / 1000000L;
    ts.tv_nsec = (us % 1000000L) * 1000L;
    nanosleep(&ts, NULL);
}

static Message make_msg(unsigned long long id, int sender_id, const char *sender,
                        const char *text) {
    Message m;
    memset(&m, 0, sizeof(m));
    m.message_id = id;
    m.sender_id = sender_id;
    snprintf(m.sender, sizeof(m.sender), "%s", sender);
    snprintf(m.recipient, sizeof(m.recipient), "*");
    snprintf(m.content, sizeof(m.content), "%s", text);
    m.is_public = 1;
    return m;
}

static void assert_accounting(QueueSystem *qs) {
    pthread_mutex_lock(&qs->lock);
    int sum = 0;
    for (int i = 0; i < qs->max_clients; i++) {
        sum += qs->client_queues[i].count;
    }
    assert(sum == qs->global_count);
    pthread_mutex_unlock(&qs->lock);
}

static void test_basic_fifo_and_empty(void) {
    QueueSystem qs;
    assert(queue_system_init(&qs, 4, 3, 10) == LINKIT_OK);

    Message out;
    assert(queue_try_pop_fcfs(&qs, &out) == LINKIT_ERR_NOT_FOUND);

    QueueDropReason reason = DROP_NONE;
    Message m1 = make_msg(1, 0, "Alice", "first");
    Message m2 = make_msg(2, 1, "Bob", "second");
    Message m3 = make_msg(3, 0, "Alice", "third");

    assert(queue_enqueue(&qs, 0, &m1, &reason) == LINKIT_OK && reason == DROP_NONE);
    assert(queue_enqueue(&qs, 1, &m2, &reason) == LINKIT_OK && reason == DROP_NONE);
    assert(queue_enqueue(&qs, 0, &m3, &reason) == LINKIT_OK && reason == DROP_NONE);
    assert_accounting(&qs);

    assert(queue_try_pop_fcfs(&qs, &out) == LINKIT_OK);
    assert(out.message_id == 1 && strcmp(out.content, "first") == 0);
    assert(queue_try_pop_fcfs(&qs, &out) == LINKIT_OK);
    assert(out.message_id == 2 && strcmp(out.content, "second") == 0);
    assert(queue_try_pop_fcfs(&qs, &out) == LINKIT_OK);
    assert(out.message_id == 3 && strcmp(out.content, "third") == 0);
    assert(queue_try_pop_fcfs(&qs, &out) == LINKIT_ERR_NOT_FOUND);
    assert_accounting(&qs);

    queue_system_destroy(&qs);
    printf("[PASS] test_basic_fifo_and_empty\n");
}

static void test_per_client_and_global_limits(void) {
    QueueSystem qs;
    /* 4 clients, per-client cap=2, global cap=5 */
    assert(queue_system_init(&qs, 4, 2, 5) == LINKIT_OK);

    QueueDropReason reason = DROP_NONE;
    /* Fill client 0 to capacity 2 */
    assert(queue_enqueue(&qs, 0, &(Message){.message_id = 1}, &reason) == LINKIT_OK);
    assert(queue_enqueue(&qs, 0, &(Message){.message_id = 2}, &reason) == LINKIT_OK);
    /* 3rd message for client 0 must be rejected (newest rejected, older preserved) */
    assert(queue_enqueue(&qs, 0, &(Message){.message_id = 99}, &reason) == LINKIT_ERR_FULL);
    assert(reason == DROP_CLIENT_FULL);

    /* Fill remaining global capacity (3 more across clients 1 and 2 => total 5) */
    assert(queue_enqueue(&qs, 1, &(Message){.message_id = 3}, &reason) == LINKIT_OK);
    assert(queue_enqueue(&qs, 1, &(Message){.message_id = 4}, &reason) == LINKIT_OK);
    assert(queue_enqueue(&qs, 2, &(Message){.message_id = 5}, &reason) == LINKIT_OK);

    /* Client 3 has empty per-client queue, but global queue (5) is full */
    assert(queue_enqueue(&qs, 3, &(Message){.message_id = 100}, &reason) == LINKIT_ERR_FULL);
    assert(reason == DROP_GLOBAL_FULL);

    QueueStats stats;
    queue_get_stats(&qs, &stats);
    assert(stats.admitted == 5);
    assert(stats.dropped_client_full == 1);
    assert(stats.dropped_global_full == 1);
    assert(stats.current_global_count == 5);
    assert(stats.peak_global_count == 5);
    assert_accounting(&qs);

    /* Verify oldest items were preserved (not overwritten by 99 or 100) */
    for (unsigned long long expected = 1; expected <= 5; expected++) {
        Message out;
        assert(queue_try_pop_fcfs(&qs, &out) == LINKIT_OK);
        assert(out.message_id == expected);
    }
    assert_accounting(&qs);

    queue_system_destroy(&qs);
    printf("[PASS] test_per_client_and_global_limits\n");
}

typedef struct {
    QueueSystem *qs;
    int client_id;
    int count;
    int admitted_count;
} ProducerArg;

typedef struct {
    QueueSystem *qs;
    int consumed_count;
    pthread_mutex_t *seen_lock;
    int *seen;
    int total_ids;
} ConsumerArg;

static void *producer_fn(void *arg) {
    ProducerArg *pa = (ProducerArg *)arg;
    for (int i = 0; i < pa->count; i++) {
        unsigned long long id = (unsigned long long)(pa->client_id * pa->count + i + 1);
        Message m = make_msg(id, pa->client_id, "User", "payload");
        QueueDropReason reason = DROP_NONE;
        while (queue_enqueue(pa->qs, pa->client_id, &m, &reason) == LINKIT_ERR_FULL) {
            sleep_us(100);
        }
        pa->admitted_count++;
    }
    return NULL;
}

static void *consumer_fn(void *arg) {
    ConsumerArg *ca = (ConsumerArg *)arg;
    while (1) {
        Message m;
        if (queue_pop_fcfs(ca->qs, &m) != LINKIT_OK) {
            break;
        }
        assert(m.message_id >= 1 && m.message_id <= (unsigned long long)ca->total_ids);
        pthread_mutex_lock(ca->seen_lock);
        assert(ca->seen[m.message_id] == 0);
        ca->seen[m.message_id] = 1;
        pthread_mutex_unlock(ca->seen_lock);
        ca->consumed_count++;
    }
    return NULL;
}

static void test_concurrent_producers_consumers_and_shutdown(void) {
    QueueSystem qs;
    const int num_clients = 4;
    const int per_producer = 150;
    const int total_msgs = num_clients * per_producer;
    assert(queue_system_init(&qs, num_clients, 20, 60) == LINKIT_OK);

    int *seen = calloc((size_t)(total_msgs + 1), sizeof(int));
    assert(seen != NULL);
    pthread_mutex_t seen_lock = PTHREAD_MUTEX_INITIALIZER;

    pthread_t prod_threads[4];
    ProducerArg prod_args[4];
    pthread_t cons_threads[4];
    ConsumerArg cons_args[4];

    for (int i = 0; i < 4; i++) {
        cons_args[i].qs = &qs;
        cons_args[i].consumed_count = 0;
        cons_args[i].seen_lock = &seen_lock;
        cons_args[i].seen = seen;
        cons_args[i].total_ids = total_msgs;
        assert(pthread_create(&cons_threads[i], NULL, consumer_fn, &cons_args[i]) == 0);
    }

    for (int i = 0; i < num_clients; i++) {
        prod_args[i].qs = &qs;
        prod_args[i].client_id = i;
        prod_args[i].count = per_producer;
        prod_args[i].admitted_count = 0;
        assert(pthread_create(&prod_threads[i], NULL, producer_fn, &prod_args[i]) == 0);
    }

    int total_admitted = 0;
    for (int i = 0; i < num_clients; i++) {
        pthread_join(prod_threads[i], NULL);
        total_admitted += prod_args[i].admitted_count;
    }

    /* Wait until consumers drain the queue before calling shutdown */
    while (1) {
        QueueStats st;
        queue_get_stats(&qs, &st);
        if (st.current_global_count == 0) {
            break;
        }
        sleep_us(500);
    }

    queue_system_shutdown(&qs);

    int total_consumed = 0;
    for (int i = 0; i < 4; i++) {
        pthread_join(cons_threads[i], NULL);
        total_consumed += cons_args[i].consumed_count;
    }

    assert(total_admitted == total_msgs);
    assert(total_consumed == total_msgs);
    for (int id = 1; id <= total_msgs; id++) {
        assert(seen[id] == 1);
    }
    assert_accounting(&qs);

    free(seen);
    pthread_mutex_destroy(&seen_lock);
    queue_system_destroy(&qs);
    printf("[PASS] test_concurrent_producers_consumers_and_shutdown\n");
}

static void test_shutdown_discards_pending_cleanly(void) {
    QueueSystem qs;
    assert(queue_system_init(&qs, 2, 10, 20) == LINKIT_OK);

    QueueDropReason reason = DROP_NONE;
    assert(queue_enqueue(&qs, 0, &(Message){.message_id = 1}, &reason) == LINKIT_OK);
    assert(queue_enqueue(&qs, 1, &(Message){.message_id = 2}, &reason) == LINKIT_OK);

    queue_system_shutdown(&qs);

    QueueStats st;
    queue_get_stats(&qs, &st);
    assert(st.discarded_shutdown == 2);
    assert(st.current_global_count == 0);

    /* Enqueue after shutdown must fail cleanly */
    assert(queue_enqueue(&qs, 0, &(Message){.message_id = 3}, &reason) == LINKIT_ERR_INVALID);
    assert(reason == DROP_SHUTDOWN);

    Message out;
    assert(queue_pop_fcfs(&qs, &out) == LINKIT_ERR_NOT_FOUND);

    queue_system_destroy(&qs);
    printf("[PASS] test_shutdown_discards_pending_cleanly\n");
}

int main(void) {
    test_basic_fifo_and_empty();
    test_per_client_and_global_limits();
    test_concurrent_producers_consumers_and_shutdown();
    test_shutdown_discards_pending_cleanly();
    printf("All queue unit and concurrency tests passed.\n");
    return 0;
}
