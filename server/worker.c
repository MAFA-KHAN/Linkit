#include "worker.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static void simulate_delivery_cost(unsigned int service_cost_us) {
    if (service_cost_us > 0) {
        struct timespec ts;
        ts.tv_sec = (time_t)(service_cost_us / 1000000U);
        ts.tv_nsec = (long)(service_cost_us % 1000000U) * 1000L;
        nanosleep(&ts, NULL);
    }
}

int delivery_stats_init(DeliveryStats *stats) {
    if (stats == NULL) {
        return LINKIT_ERR_INVALID;
    }
    memset(stats, 0, sizeof(*stats));
    if (pthread_mutex_init(&stats->lock, NULL) != 0) {
        return LINKIT_ERR_MEMORY;
    }
    return LINKIT_OK;
}

void delivery_stats_destroy(DeliveryStats *stats) {
    if (stats == NULL) {
        return;
    }
    pthread_mutex_destroy(&stats->lock);
}

void delivery_stats_snapshot(DeliveryStats *stats, unsigned long long *delivered,
                             unsigned long long *failed,
                             unsigned long long *recipient_ops) {
    if (stats == NULL) {
        return;
    }
    pthread_mutex_lock(&stats->lock);
    if (delivered) *delivered = stats->messages_delivered;
    if (failed) *failed = stats->messages_failed;
    if (recipient_ops) *recipient_ops = stats->recipient_deliveries;
    pthread_mutex_unlock(&stats->lock);
}

static void *worker_thread_fn(void *arg) {
    WorkerPool *pool = (WorkerPool *)arg;

    while (1) {
        Message msg;
        if (scheduler_pop_next(pool->scheduler, pool->queues, &msg) != LINKIT_OK) {
            break;
        }

        clock_gettime(CLOCK_MONOTONIC, &msg.service_start_time);

        int ok = 0;
        int recipients = 0;

        /* Deliver without holding queue, scheduler, or client-table locks. */
        if (msg.is_public) {
            int rc = client_broadcast_chat(pool->clients, msg.sender, msg.content,
                                           msg.sender_id);
            if (rc >= 0) {
                ok = 1;
                recipients = rc;
            }
        } else {
            int rc = client_send_private(pool->clients, msg.sender, msg.recipient,
                                         msg.content);
            if (rc == LINKIT_OK) {
                ok = 1;
                recipients = 1;
            } else if (rc == LINKIT_ERR_NOT_FOUND) {
                char err_line[256];
                snprintf(err_line, sizeof(err_line), "ERR User '%s' is not online",
                         msg.recipient);
                client_send_line(pool->clients, msg.sender_id, err_line);
            }
        }

        /* Apply modeled service cost once per intended recipient delivery operation,
           outside all shared locks. */
        if (ok && recipients > 0 && pool->service_cost_us > 0) {
            for (int r = 0; r < recipients; r++) {
                simulate_delivery_cost(pool->service_cost_us);
            }
        }

        clock_gettime(CLOCK_MONOTONIC, &msg.completion_time);

        pthread_mutex_lock(&pool->stats->lock);
        if (ok) {
            pool->stats->messages_delivered++;
            pool->stats->recipient_deliveries += (unsigned long long)recipients;
        } else {
            pool->stats->messages_failed++;
        }
        pthread_mutex_unlock(&pool->stats->lock);

        if (pool->metrics != NULL) {
            ClientLabel lbl =
                oracle_lookup_label(&pool->scheduler->oracle_labels, msg.sender);
            metrics_record_delivery(pool->metrics, &msg, lbl, ok, recipients);
        }

        if (pool->logger != NULL) {
            logger_log(pool->logger, ok ? "DELIVER" : "DELIVER_FAIL",
                       "msg_id=%llu sender=%s type=%s target=%s recipients=%d",
                       msg.message_id, msg.sender,
                       msg.is_public ? "PUBLIC" : "PRIVATE",
                       msg.is_public ? "*" : msg.recipient, recipients);
        }
    }

    return NULL;
}

int worker_pool_start(WorkerPool *pool, int worker_count, unsigned int service_cost_us,
                      QueueSystem *queues, Scheduler *scheduler, ClientManager *clients,
                      Logger *logger, DeliveryStats *stats, MetricsCollector *metrics) {
    if (pool == NULL || worker_count <= 0 || queues == NULL || scheduler == NULL ||
        clients == NULL || stats == NULL) {
        return LINKIT_ERR_INVALID;
    }

    memset(pool, 0, sizeof(*pool));
    pool->threads = calloc((size_t)worker_count, sizeof(pthread_t));
    if (pool->threads == NULL) {
        return LINKIT_ERR_MEMORY;
    }
    pool->worker_count = worker_count;
    pool->service_cost_us = service_cost_us;
    pool->queues = queues;
    pool->scheduler = scheduler;
    pool->clients = clients;
    pool->logger = logger;
    pool->stats = stats;
    pool->metrics = metrics;
    pool->running = 1;

    for (int i = 0; i < worker_count; i++) {
        if (pthread_create(&pool->threads[i], NULL, worker_thread_fn, pool) != 0) {
            queue_system_shutdown(queues);
            for (int j = 0; j < i; j++) {
                pthread_join(pool->threads[j], NULL);
            }
            free(pool->threads);
            pool->threads = NULL;
            return LINKIT_ERR_MEMORY;
        }
        pool->started_count++;
    }

    return LINKIT_OK;
}

void worker_pool_stop_and_join(WorkerPool *pool) {
    if (pool == NULL || pool->threads == NULL) {
        return;
    }
    pool->running = 0;
    for (int i = 0; i < pool->started_count; i++) {
        pthread_join(pool->threads[i], NULL);
    }
    free(pool->threads);
    pool->threads = NULL;
    pool->started_count = 0;
}
