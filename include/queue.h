#ifndef LINKIT_QUEUE_H
#define LINKIT_QUEUE_H

#include "common.h"
#include <pthread.h>

typedef enum {
    DROP_NONE = 0,
    DROP_CLIENT_FULL,
    DROP_GLOBAL_FULL,
    DROP_SHUTDOWN,
    DROP_CLIENT_INACTIVE
} QueueDropReason;

typedef struct {
    Message msg;
    unsigned long long enqueue_seq;
} QueuedItem;

typedef struct {
    QueuedItem *items;
    int capacity;
    int head;
    int tail;
    int count;
} ClientQueue;

typedef struct {
    unsigned long long admitted;
    unsigned long long dropped_client_full;
    unsigned long long dropped_global_full;
    unsigned long long dropped_inactive;
    unsigned long long discarded_shutdown;
    int current_global_count;
    int peak_global_count;
} QueueStats;

typedef struct {
    ClientQueue *client_queues;
    int max_clients;
    int per_client_capacity;
    int global_capacity;
    int global_count;
    int peak_global_count;
    int shutting_down;
    unsigned long long next_seq;

    unsigned long long total_admitted;
    unsigned long long total_dropped_client_full;
    unsigned long long total_dropped_global_full;
    unsigned long long total_dropped_inactive;
    unsigned long long total_discarded_shutdown;

    pthread_mutex_t lock;
    pthread_cond_t not_empty;
} QueueSystem;

int queue_system_init(QueueSystem *qs, int max_clients, int per_client_capacity,
                      int global_capacity);
void queue_system_destroy(QueueSystem *qs);

int queue_enqueue(QueueSystem *qs, int client_id, const Message *msg,
                  QueueDropReason *reason_out);
int queue_pop_fcfs(QueueSystem *qs, Message *out_msg);
int queue_try_pop_fcfs(QueueSystem *qs, Message *out_msg);
int queue_pop_client_locked(QueueSystem *qs, int client_id, Message *out_msg);
int queue_clear_client(QueueSystem *qs, int client_id);
void queue_system_shutdown(QueueSystem *qs);
void queue_get_stats(QueueSystem *qs, QueueStats *out_stats);
const char *queue_drop_reason_str(QueueDropReason reason);

#endif /* LINKIT_QUEUE_H */
