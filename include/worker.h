#ifndef LINKIT_WORKER_H
#define LINKIT_WORKER_H

#include "client.h"
#include "logger.h"
#include "metrics.h"
#include "queue.h"
#include "scheduler.h"
#include <pthread.h>

typedef struct {
    unsigned long long messages_delivered;
    unsigned long long messages_failed;
    unsigned long long recipient_deliveries;
    pthread_mutex_t lock;
} DeliveryStats;

typedef struct {
    pthread_t *threads;
    int worker_count;
    int started_count;
    unsigned int service_cost_us;
    QueueSystem *queues;
    Scheduler *scheduler;
    ClientManager *clients;
    Logger *logger;
    DeliveryStats *stats;
    MetricsCollector *metrics;
    volatile int running;
} WorkerPool;

int delivery_stats_init(DeliveryStats *stats);
void delivery_stats_destroy(DeliveryStats *stats);
void delivery_stats_snapshot(DeliveryStats *stats, unsigned long long *delivered,
                             unsigned long long *failed,
                             unsigned long long *recipient_ops);

int worker_pool_start(WorkerPool *pool, int worker_count, unsigned int service_cost_us,
                      QueueSystem *queues, Scheduler *scheduler, ClientManager *clients,
                      Logger *logger, DeliveryStats *stats, MetricsCollector *metrics);
void worker_pool_stop_and_join(WorkerPool *pool);

#endif /* LINKIT_WORKER_H */
