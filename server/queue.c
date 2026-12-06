#include "queue.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

int queue_system_init(QueueSystem *qs, int max_clients, int per_client_capacity,
                      int global_capacity) {
    if (qs == NULL || max_clients <= 0 || per_client_capacity <= 0 ||
        global_capacity < per_client_capacity) {
        return LINKIT_ERR_INVALID;
    }

    memset(qs, 0, sizeof(*qs));
    qs->client_queues = calloc((size_t)max_clients, sizeof(ClientQueue));
    if (qs->client_queues == NULL) {
        return LINKIT_ERR_MEMORY;
    }

    for (int i = 0; i < max_clients; i++) {
        qs->client_queues[i].items =
            calloc((size_t)per_client_capacity, sizeof(QueuedItem));
        if (qs->client_queues[i].items == NULL) {
            for (int j = 0; j < i; j++) {
                free(qs->client_queues[j].items);
            }
            free(qs->client_queues);
            qs->client_queues = NULL;
            return LINKIT_ERR_MEMORY;
        }
        qs->client_queues[i].capacity = per_client_capacity;
    }

    qs->max_clients = max_clients;
    qs->per_client_capacity = per_client_capacity;
    qs->global_capacity = global_capacity;

    if (pthread_mutex_init(&qs->lock, NULL) != 0) {
        for (int i = 0; i < max_clients; i++) {
            free(qs->client_queues[i].items);
        }
        free(qs->client_queues);
        qs->client_queues = NULL;
        return LINKIT_ERR_MEMORY;
    }
    pthread_condattr_t cond_attr;
    pthread_condattr_init(&cond_attr);
    pthread_condattr_setclock(&cond_attr, CLOCK_MONOTONIC);
    int cond_rc = pthread_cond_init(&qs->not_empty, &cond_attr);
    pthread_condattr_destroy(&cond_attr);
    if (cond_rc != 0) {
        pthread_mutex_destroy(&qs->lock);
        for (int i = 0; i < max_clients; i++) {
            free(qs->client_queues[i].items);
        }
        free(qs->client_queues);
        qs->client_queues = NULL;
        return LINKIT_ERR_MEMORY;
    }

    return LINKIT_OK;
}

void queue_system_destroy(QueueSystem *qs) {
    if (qs == NULL) {
        return;
    }
    if (qs->client_queues != NULL) {
        for (int i = 0; i < qs->max_clients; i++) {
            free(qs->client_queues[i].items);
            qs->client_queues[i].items = NULL;
        }
        free(qs->client_queues);
        qs->client_queues = NULL;
    }
    pthread_cond_destroy(&qs->not_empty);
    pthread_mutex_destroy(&qs->lock);
    qs->max_clients = 0;
}

int queue_enqueue(QueueSystem *qs, int client_id, const Message *msg,
                  QueueDropReason *reason_out) {
    if (reason_out != NULL) {
        *reason_out = DROP_NONE;
    }
    if (qs == NULL || msg == NULL || client_id < 0 || client_id >= qs->max_clients) {
        if (reason_out != NULL) {
            *reason_out = DROP_CLIENT_INACTIVE;
        }
        return LINKIT_ERR_INVALID;
    }

    pthread_mutex_lock(&qs->lock);

    if (qs->shutting_down) {
        if (reason_out != NULL) {
            *reason_out = DROP_SHUTDOWN;
        }
        pthread_mutex_unlock(&qs->lock);
        return LINKIT_ERR_INVALID;
    }

    ClientQueue *cq = &qs->client_queues[client_id];
    if (cq->count >= cq->capacity) {
        qs->total_dropped_client_full++;
        if (reason_out != NULL) {
            *reason_out = DROP_CLIENT_FULL;
        }
        pthread_mutex_unlock(&qs->lock);
        return LINKIT_ERR_FULL;
    }

    if (qs->global_count >= qs->global_capacity) {
        qs->total_dropped_global_full++;
        if (reason_out != NULL) {
            *reason_out = DROP_GLOBAL_FULL;
        }
        pthread_mutex_unlock(&qs->lock);
        return LINKIT_ERR_FULL;
    }

    QueuedItem *slot = &cq->items[cq->tail];
    slot->msg = *msg;
    slot->enqueue_seq = ++qs->next_seq;
    cq->tail = (cq->tail + 1) % cq->capacity;
    cq->count++;

    qs->global_count++;
    if (qs->global_count > qs->peak_global_count) {
        qs->peak_global_count = qs->global_count;
    }
    qs->total_admitted++;

    pthread_cond_signal(&qs->not_empty);
    pthread_mutex_unlock(&qs->lock);
    return LINKIT_OK;
}

int queue_pop_client_locked(QueueSystem *qs, int client_id, Message *out_msg) {
    if (qs == NULL || out_msg == NULL || client_id < 0 || client_id >= qs->max_clients) {
        return LINKIT_ERR_INVALID;
    }
    ClientQueue *chosen = &qs->client_queues[client_id];
    if (chosen->count <= 0) {
        return LINKIT_ERR_NOT_FOUND;
    }
    *out_msg = chosen->items[chosen->head].msg;
    chosen->head = (chosen->head + 1) % chosen->capacity;
    chosen->count--;
    qs->global_count--;
    return LINKIT_OK;
}

static int pop_fcfs_locked(QueueSystem *qs, Message *out_msg) {
    int best_client = -1;
    unsigned long long best_seq = ULLONG_MAX;

    for (int i = 0; i < qs->max_clients; i++) {
        ClientQueue *cq = &qs->client_queues[i];
        if (cq->count > 0) {
            QueuedItem *head_item = &cq->items[cq->head];
            if (head_item->enqueue_seq < best_seq) {
                best_seq = head_item->enqueue_seq;
                best_client = i;
            }
        }
    }

    if (best_client < 0) {
        return LINKIT_ERR_NOT_FOUND;
    }

    return queue_pop_client_locked(qs, best_client, out_msg);
}

int queue_pop_fcfs(QueueSystem *qs, Message *out_msg) {
    if (qs == NULL || out_msg == NULL) {
        return LINKIT_ERR_INVALID;
    }

    pthread_mutex_lock(&qs->lock);
    while (qs->global_count == 0 && !qs->shutting_down) {
        pthread_cond_wait(&qs->not_empty, &qs->lock);
    }

    if (qs->shutting_down && qs->global_count == 0) {
        pthread_mutex_unlock(&qs->lock);
        return LINKIT_ERR_NOT_FOUND;
    }

    int rc = pop_fcfs_locked(qs, out_msg);
    pthread_mutex_unlock(&qs->lock);
    return rc;
}

int queue_try_pop_fcfs(QueueSystem *qs, Message *out_msg) {
    if (qs == NULL || out_msg == NULL) {
        return LINKIT_ERR_INVALID;
    }
    pthread_mutex_lock(&qs->lock);
    int rc = pop_fcfs_locked(qs, out_msg);
    pthread_mutex_unlock(&qs->lock);
    return rc;
}

int queue_clear_client(QueueSystem *qs, int client_id) {
    if (qs == NULL || client_id < 0 || client_id >= qs->max_clients) {
        return 0;
    }
    pthread_mutex_lock(&qs->lock);
    ClientQueue *cq = &qs->client_queues[client_id];
    int cleared = cq->count;
    cq->head = 0;
    cq->tail = 0;
    cq->count = 0;
    qs->global_count -= cleared;
    if (qs->global_count < 0) {
        qs->global_count = 0;
    }
    pthread_mutex_unlock(&qs->lock);
    return cleared;
}

void queue_system_shutdown(QueueSystem *qs) {
    if (qs == NULL) {
        return;
    }
    pthread_mutex_lock(&qs->lock);
    qs->shutting_down = 1;
    if (qs->global_count > 0) {
        qs->total_discarded_shutdown += (unsigned long long)qs->global_count;
        for (int i = 0; i < qs->max_clients; i++) {
            qs->client_queues[i].head = 0;
            qs->client_queues[i].tail = 0;
            qs->client_queues[i].count = 0;
        }
        qs->global_count = 0;
    }
    pthread_cond_broadcast(&qs->not_empty);
    pthread_mutex_unlock(&qs->lock);
}

void queue_get_stats(QueueSystem *qs, QueueStats *out_stats) {
    if (qs == NULL || out_stats == NULL) {
        return;
    }
    pthread_mutex_lock(&qs->lock);
    out_stats->admitted = qs->total_admitted;
    out_stats->dropped_client_full = qs->total_dropped_client_full;
    out_stats->dropped_global_full = qs->total_dropped_global_full;
    out_stats->dropped_inactive = qs->total_dropped_inactive;
    out_stats->discarded_shutdown = qs->total_discarded_shutdown;
    out_stats->current_global_count = qs->global_count;
    out_stats->peak_global_count = qs->peak_global_count;
    pthread_mutex_unlock(&qs->lock);
}

const char *queue_drop_reason_str(QueueDropReason reason) {
    switch (reason) {
    case DROP_NONE:
        return "none";
    case DROP_CLIENT_FULL:
        return "per-client queue full";
    case DROP_GLOBAL_FULL:
        return "global queue full";
    case DROP_SHUTDOWN:
        return "server shutting down";
    case DROP_CLIENT_INACTIVE:
        return "client inactive";
    default:
        return "unknown";
    }
}
