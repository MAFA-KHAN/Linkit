#ifndef LINKIT_METRICS_H
#define LINKIT_METRICS_H

#include "common.h"
#include "scheduler.h"
#include <pthread.h>
#include <time.h>

typedef struct {
    unsigned long long message_id;
    char sender[LINKIT_MAX_USERNAME_LEN];
    ClientLabel label;
    int is_public;
    int delivered;
    int recipients;
    double queue_wait_ms;
    double latency_ms;
} MessageMetricRecord;

typedef struct {
    unsigned long long total_delivered;
    unsigned long long total_failed;
    unsigned long long total_recipient_ops;
    unsigned long long honest_delivered;
    unsigned long long abusive_delivered;
    unsigned long long honest_dropped;
    unsigned long long abusive_dropped;

    int labels_available;
    double abusive_service_share; /* valid only when labels_available == 1 */

    double mean_queue_wait_ms;
    double mean_latency_ms;
    double median_latency_ms;
    double p95_latency_ms;
    double throughput_msgs_per_sec;
    double elapsed_seconds;
} MetricsSummary;

typedef struct {
    MessageMetricRecord *records;
    size_t count;
    size_t capacity;

    unsigned long long total_delivered;
    unsigned long long total_failed;
    unsigned long long total_recipient_ops;
    unsigned long long honest_delivered;
    unsigned long long abusive_delivered;
    unsigned long long honest_dropped;
    unsigned long long abusive_dropped;

    int labels_available;
    struct timespec start_time;
    pthread_mutex_t lock;
} MetricsCollector;

int metrics_init(MetricsCollector *mc, int labels_available);
void metrics_destroy(MetricsCollector *mc);
void metrics_set_labels_available(MetricsCollector *mc, int available);

void metrics_record_delivery(MetricsCollector *mc, const Message *msg,
                             ClientLabel label, int delivered, int recipients);
void metrics_record_drop(MetricsCollector *mc, ClientLabel label);
void metrics_compute_summary(MetricsCollector *mc, MetricsSummary *out);
int metrics_export_csv(MetricsCollector *mc, const char *path);

#endif /* LINKIT_METRICS_H */
