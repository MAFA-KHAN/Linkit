#ifndef LINKIT_SERVER_H
#define LINKIT_SERVER_H

#include "ai_predictor.h"
#include "client.h"
#include "common.h"
#include "features.h"
#include "logger.h"
#include "metrics.h"
#include "monitor.h"
#include "queue.h"
#include "scheduler.h"
#include "worker.h"
#include <pthread.h>
#include <signal.h>

typedef struct {
    ServerConfig config;
    int listen_fd;
    volatile sig_atomic_t running;
    ClientManager clients;
    QueueSystem queues;
    Scheduler scheduler;
    AIPredictor ai_predictor;
    ClientFeatureHistory *client_histories;
    DeliveryStats delivery_stats;
    MetricsCollector metrics;
    WorkerPool workers;
    MonitorThread monitor;
    Logger logger;
    char labels_path[256];
    char model_path[256];
    char metrics_csv_path[256];
    unsigned long long next_message_id;
    pthread_mutex_t id_lock;
} LinkitServer;

int server_init(LinkitServer *srv, const ServerConfig *cfg, const char *labels_path,
                const char *model_path, int model_explicit,
                const char *metrics_csv_path);
int server_run(LinkitServer *srv);
void server_request_stop(LinkitServer *srv);
void server_destroy(LinkitServer *srv);

#endif /* LINKIT_SERVER_H */
