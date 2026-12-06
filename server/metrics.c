#include "metrics.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static double timespec_diff_ms(struct timespec start, struct timespec end) {
    double sec = (double)(end.tv_sec - start.tv_sec);
    double nsec = (double)(end.tv_nsec - start.tv_nsec);
    double ms = (sec * 1000.0) + (nsec / 1000000.0);
    return ms < 0.0 ? 0.0 : ms;
}

static int cmp_double(const void *a, const void *b) {
    double da = *(const double *)a;
    double db = *(const double *)b;
    if (da < db) return -1;
    if (da > db) return 1;
    return 0;
}

int metrics_init(MetricsCollector *mc, int labels_available) {
    if (mc == NULL) {
        return LINKIT_ERR_INVALID;
    }
    memset(mc, 0, sizeof(*mc));
    mc->capacity = 1024;
    mc->records = calloc(mc->capacity, sizeof(MessageMetricRecord));
    if (mc->records == NULL) {
        return LINKIT_ERR_MEMORY;
    }
    mc->labels_available = labels_available ? 1 : 0;
    clock_gettime(CLOCK_MONOTONIC, &mc->start_time);
    if (pthread_mutex_init(&mc->lock, NULL) != 0) {
        free(mc->records);
        mc->records = NULL;
        return LINKIT_ERR_MEMORY;
    }
    return LINKIT_OK;
}

void metrics_destroy(MetricsCollector *mc) {
    if (mc == NULL) {
        return;
    }
    free(mc->records);
    mc->records = NULL;
    mc->count = 0;
    mc->capacity = 0;
    pthread_mutex_destroy(&mc->lock);
}

void metrics_set_labels_available(MetricsCollector *mc, int available) {
    if (mc == NULL) {
        return;
    }
    pthread_mutex_lock(&mc->lock);
    mc->labels_available = available ? 1 : 0;
    pthread_mutex_unlock(&mc->lock);
}

void metrics_record_delivery(MetricsCollector *mc, const Message *msg,
                             ClientLabel label, int delivered, int recipients) {
    if (mc == NULL || msg == NULL) {
        return;
    }
    double qwait_ms = timespec_diff_ms(msg->arrival_time, msg->service_start_time);
    double lat_ms = timespec_diff_ms(msg->arrival_time, msg->completion_time);

    pthread_mutex_lock(&mc->lock);
    if (delivered) {
        mc->total_delivered++;
        mc->total_recipient_ops += (unsigned long long)recipients;
        if (mc->labels_available) {
            if (label == LABEL_ABUSIVE) {
                mc->abusive_delivered++;
            } else if (label == LABEL_HONEST) {
                mc->honest_delivered++;
            }
        }
    } else {
        mc->total_failed++;
    }

    if (mc->count >= mc->capacity) {
        size_t new_cap = mc->capacity * 2;
        MessageMetricRecord *grown =
            realloc(mc->records, new_cap * sizeof(MessageMetricRecord));
        if (grown != NULL) {
            mc->records = grown;
            mc->capacity = new_cap;
        }
    }

    if (mc->count < mc->capacity) {
        MessageMetricRecord *r = &mc->records[mc->count++];
        r->message_id = msg->message_id;
        snprintf(r->sender, sizeof(r->sender), "%s", msg->sender);
        r->label = label;
        r->is_public = msg->is_public;
        r->delivered = delivered ? 1 : 0;
        r->recipients = recipients;
        r->queue_wait_ms = qwait_ms;
        r->latency_ms = lat_ms;
    }
    pthread_mutex_unlock(&mc->lock);
}

void metrics_record_drop(MetricsCollector *mc, ClientLabel label) {
    if (mc == NULL) {
        return;
    }
    pthread_mutex_lock(&mc->lock);
    if (mc->labels_available) {
        if (label == LABEL_ABUSIVE) {
            mc->abusive_dropped++;
        } else if (label == LABEL_HONEST) {
            mc->honest_dropped++;
        }
    }
    pthread_mutex_unlock(&mc->lock);
}

void metrics_compute_summary(MetricsCollector *mc, MetricsSummary *out) {
    if (mc == NULL || out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));

    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);

    pthread_mutex_lock(&mc->lock);
    out->total_delivered = mc->total_delivered;
    out->total_failed = mc->total_failed;
    out->total_recipient_ops = mc->total_recipient_ops;
    out->honest_delivered = mc->honest_delivered;
    out->abusive_delivered = mc->abusive_delivered;
    out->honest_dropped = mc->honest_dropped;
    out->abusive_dropped = mc->abusive_dropped;
    out->labels_available = mc->labels_available;

    double elapsed_s = timespec_diff_ms(mc->start_time, now) / 1000.0;
    if (elapsed_s < 1e-6) {
        elapsed_s = 1e-6;
    }
    out->elapsed_seconds = elapsed_s;
    out->throughput_msgs_per_sec = (double)mc->total_delivered / elapsed_s;

    if (mc->labels_available && mc->total_delivered > 0) {
        out->abusive_service_share =
            (double)mc->abusive_delivered / (double)mc->total_delivered;
    } else {
        out->abusive_service_share = -1.0;
    }

    size_t del_count = 0;
    for (size_t i = 0; i < mc->count; i++) {
        if (mc->records[i].delivered) {
            del_count++;
        }
    }

    if (del_count > 0) {
        double *latencies = malloc(del_count * sizeof(double));
        if (latencies != NULL) {
            double sum_wait = 0.0;
            double sum_lat = 0.0;
            size_t idx = 0;
            for (size_t i = 0; i < mc->count; i++) {
                if (mc->records[i].delivered) {
                    latencies[idx++] = mc->records[i].latency_ms;
                    sum_wait += mc->records[i].queue_wait_ms;
                    sum_lat += mc->records[i].latency_ms;
                }
            }
            qsort(latencies, del_count, sizeof(double), cmp_double);
            out->mean_queue_wait_ms = sum_wait / (double)del_count;
            out->mean_latency_ms = sum_lat / (double)del_count;
            if (del_count % 2 == 1) {
                out->median_latency_ms = latencies[del_count / 2];
            } else {
                out->median_latency_ms =
                    0.5 * (latencies[del_count / 2 - 1] + latencies[del_count / 2]);
            }
            size_t p95_idx = (size_t)ceil(0.95 * (double)del_count);
            if (p95_idx == 0) p95_idx = 1;
            if (p95_idx > del_count) p95_idx = del_count;
            out->p95_latency_ms = latencies[p95_idx - 1];
            free(latencies);
        }
    }

    pthread_mutex_unlock(&mc->lock);
}

static const char *label_to_str(ClientLabel label) {
    if (label == LABEL_HONEST) return "honest";
    if (label == LABEL_ABUSIVE) return "abusive";
    return "unknown";
}

int metrics_export_csv(MetricsCollector *mc, const char *path) {
    if (mc == NULL || path == NULL) {
        return LINKIT_ERR_INVALID;
    }
    FILE *fp = fopen(path, "w");
    if (fp == NULL) {
        return LINKIT_ERR_IO;
    }

    fprintf(fp, "message_id,sender,label,is_public,delivered,recipients,queue_wait_ms,latency_ms\n");
    pthread_mutex_lock(&mc->lock);
    for (size_t i = 0; i < mc->count; i++) {
        const MessageMetricRecord *r = &mc->records[i];
        fprintf(fp, "%llu,%s,%s,%d,%d,%d,%.4f,%.4f\n",
                r->message_id, r->sender, label_to_str(r->label),
                r->is_public, r->delivered, r->recipients,
                r->queue_wait_ms, r->latency_ms);
    }
    pthread_mutex_unlock(&mc->lock);
    fclose(fp);
    return LINKIT_OK;
}
