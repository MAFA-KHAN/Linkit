#ifndef LINKIT_MONITOR_H
#define LINKIT_MONITOR_H

#include "ai_predictor.h"
#include "client.h"
#include "logger.h"
#include "metrics.h"
#include "queue.h"
#include "scheduler.h"
#include "worker.h"
#include <pthread.h>

typedef struct {
    pthread_t thread;
    int started;
    int interval_ms;
    int running;
    pthread_mutex_t lock;
    pthread_cond_t stop_cond;

    ClientManager *clients;
    QueueSystem *queues;
    Scheduler *scheduler;
    MetricsCollector *metrics;
    const AIPredictor *ai_predictor;
    DeliveryStats *delivery_stats;
    Logger *logger;
    unsigned int service_cost_us;
} MonitorThread;

int monitor_start(MonitorThread *mon, int interval_ms, unsigned int service_cost_us,
                  ClientManager *clients, QueueSystem *queues, Scheduler *scheduler,
                  MetricsCollector *metrics, const AIPredictor *ai_predictor,
                  DeliveryStats *delivery_stats, Logger *logger);
void monitor_write_live_status(MonitorThread *mon, int server_running);
void monitor_stop_and_join(MonitorThread *mon);

#endif /* LINKIT_MONITOR_H */
