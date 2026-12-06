#include "monitor.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef struct {
    int id;
    char username[LINKIT_MAX_USERNAME_LEN];
    char addr_str[64];
    int registered;
} ClientSnap;

void monitor_write_live_status(MonitorThread *mon, int server_running) {
    if (mon == NULL || mon->clients == NULL || mon->queues == NULL ||
        mon->scheduler == NULL || mon->metrics == NULL) {
        return;
    }

    int max_c = mon->clients->max_clients;
    ClientSnap *snaps = calloc((size_t)(max_c > 0 ? max_c : 1), sizeof(ClientSnap));
    if (snaps == NULL) {
        return;
    }

    int connected = 0;
    int registered = 0;
    int snap_count = 0;

    pthread_mutex_lock(&mon->clients->lock);
    connected = mon->clients->connected_count;
    registered = mon->clients->registered_count;
    for (int i = 0; i < mon->clients->max_clients; i++) {
        const ClientSlot *s = &mon->clients->slots[i];
        if (s->active) {
            snaps[snap_count].id = i;
            snaps[snap_count].registered = s->registered;
            snprintf(snaps[snap_count].username, sizeof(snaps[snap_count].username),
                     "%s", s->registered ? s->username : "(unregistered)");
            snprintf(snaps[snap_count].addr_str, sizeof(snaps[snap_count].addr_str),
                     "%s", s->addr_str);
            snap_count++;
        }
    }
    pthread_mutex_unlock(&mon->clients->lock);

    QueueStats qstats;
    queue_get_stats(mon->queues, &qstats);

    MetricsSummary msum;
    metrics_compute_summary(mon->metrics, &msum);

    SchedulingPolicy policy = scheduler_get_policy(mon->scheduler);
    int model_ok = (mon->ai_predictor != NULL && mon->ai_predictor->loaded) ? 1 : 0;
    double p0 = model_ok ? mon->ai_predictor->cold_start_prob : 0.0;
    double w0 = model_ok ? mon->ai_predictor->cold_start_weight : 1.0;

    const char *tmp_path = "logs/live_status.json.tmp";
    const char *out_path = "logs/live_status.json";
    FILE *fp = fopen(tmp_path, "w");
    if (fp == NULL) {
        free(snaps);
        return;
    }

    fprintf(fp, "{\n");
    fprintf(fp, "  \"running\": %s,\n", server_running ? "true" : "false");
    fprintf(fp, "  \"active_policy\": \"%s\",\n", scheduler_policy_to_str(policy));
    fprintf(fp, "  \"service_cost_us\": %u,\n", mon->service_cost_us);
    fprintf(fp, "  \"connected_clients\": %d,\n", connected);
    fprintf(fp, "  \"registered_clients\": %d,\n", registered);
    fprintf(fp, "  \"per_client_capacity\": %d,\n", mon->queues->per_client_capacity);
    fprintf(fp, "  \"global_capacity\": %d,\n", mon->queues->global_capacity);
    fprintf(fp, "  \"queued_messages\": %d,\n", qstats.current_global_count);
    fprintf(fp, "  \"peak_queue\": %d,\n", qstats.peak_global_count);
    fprintf(fp, "  \"admitted\": %llu,\n", qstats.admitted);
    fprintf(fp, "  \"dropped_client\": %llu,\n", qstats.dropped_client_full);
    fprintf(fp, "  \"dropped_global\": %llu,\n", qstats.dropped_global_full);
    fprintf(fp, "  \"dropped_total\": %llu,\n",
            qstats.dropped_client_full + qstats.dropped_global_full);
    fprintf(fp, "  \"delivered\": %llu,\n", msum.total_delivered);
    fprintf(fp, "  \"failed\": %llu,\n", msum.total_failed);
    fprintf(fp, "  \"throughput_msgs_per_s\": %.4f,\n", msum.throughput_msgs_per_sec);
    fprintf(fp, "  \"mean_latency_ms\": %.4f,\n", msum.mean_latency_ms);
    fprintf(fp, "  \"median_latency_ms\": %.4f,\n", msum.median_latency_ms);
    fprintf(fp, "  \"p95_latency_ms\": %.4f,\n", msum.p95_latency_ms);
    fprintf(fp, "  \"mean_queue_wait_ms\": %.4f,\n", msum.mean_queue_wait_ms);
    fprintf(fp, "  \"labels_available\": %s,\n",
            msum.labels_available ? "true" : "false");
    if (msum.labels_available) {
        fprintf(fp, "  \"honest_delivered\": %llu,\n", msum.honest_delivered);
        fprintf(fp, "  \"abusive_delivered\": %llu,\n", msum.abusive_delivered);
        fprintf(fp, "  \"honest_dropped\": %llu,\n", msum.honest_dropped);
        fprintf(fp, "  \"abusive_dropped\": %llu,\n", msum.abusive_dropped);
        if (msum.abusive_service_share >= 0.0) {
            fprintf(fp, "  \"abusive_service_share\": %.6f,\n", msum.abusive_service_share);
        } else {
            fprintf(fp, "  \"abusive_service_share\": null,\n");
        }
    } else {
        fprintf(fp, "  \"honest_delivered\": null,\n");
        fprintf(fp, "  \"abusive_delivered\": null,\n");
        fprintf(fp, "  \"honest_dropped\": null,\n");
        fprintf(fp, "  \"abusive_dropped\": null,\n");
        fprintf(fp, "  \"abusive_service_share\": null,\n");
    }
    fprintf(fp, "  \"model_available\": %s,\n", model_ok ? "true" : "false");
    if (model_ok) {
        fprintf(fp, "  \"cold_start_prob\": %.6f,\n", p0);
        fprintf(fp, "  \"cold_start_weight\": %.6f,\n", w0);
    } else {
        fprintf(fp, "  \"cold_start_prob\": null,\n");
        fprintf(fp, "  \"cold_start_weight\": null,\n");
    }
    fprintf(fp, "  \"clients\": [\n");
    for (int i = 0; i < snap_count; i++) {
        const ClientSnap *cs = &snaps[i];
        ClientLabel lbl = cs->registered
                              ? oracle_lookup_label(&mon->scheduler->oracle_labels, cs->username)
                              : LABEL_UNKNOWN;
        const char *lbl_str = (lbl == LABEL_HONEST)
                                  ? "honest"
                                  : (lbl == LABEL_ABUSIVE ? "abusive" : "unavailable");
        double active_w = cs->registered
                              ? scheduler_get_client_effective_weight(
                                    mon->scheduler, cs->id, cs->username)
                              : 0.0;
        double ai_p = 0.0;
        double ai_w = 1.0;
        if (cs->registered && model_ok) {
            pthread_mutex_lock(&mon->scheduler->lock);
            ai_p = ai_fair_get_client_prob(&mon->scheduler->ai_fair, cs->id);
            pthread_mutex_unlock(&mon->scheduler->lock);
            ai_w = ai_fair_prob_to_weight(ai_p);
        }
        int qlen = 0;
        pthread_mutex_lock(&mon->queues->lock);
        qlen = mon->queues->client_queues[cs->id].count;
        pthread_mutex_unlock(&mon->queues->lock);

        fprintf(fp,
                "    {\"id\": %d, \"username\": \"%s\", \"label\": \"%s\", "
                "\"queue_len\": %d, \"active_weight\": %.4f, ",
                cs->id, cs->username, lbl_str, qlen, active_w);
        if (cs->registered && model_ok) {
            fprintf(fp, "\"ai_prob\": %.6f, \"ai_weight\": %.4f}%s\n",
                    ai_p, ai_w, (i + 1 < snap_count) ? "," : "");
        } else {
            fprintf(fp, "\"ai_prob\": null, \"ai_weight\": null}%s\n",
                    (i + 1 < snap_count) ? "," : "");
        }
    }
    fprintf(fp, "  ]\n");
    fprintf(fp, "}\n");
    fclose(fp);

    rename(tmp_path, out_path);
    free(snaps);
}

static void *monitor_thread_fn(void *arg) {
    MonitorThread *mon = (MonitorThread *)arg;

    pthread_mutex_lock(&mon->lock);
    while (mon->running) {
        struct timespec ts;
        clock_gettime(CLOCK_MONOTONIC, &ts);
        long add_ns = (long)(mon->interval_ms % 1000) * 1000000L;
        ts.tv_sec += mon->interval_ms / 1000;
        ts.tv_nsec += add_ns;
        if (ts.tv_nsec >= 1000000000L) {
            ts.tv_sec += 1;
            ts.tv_nsec -= 1000000000L;
        }

        int rc = pthread_cond_timedwait(&mon->stop_cond, &mon->lock, &ts);
        if (!mon->running) {
            break;
        }
        if (rc == ETIMEDOUT) {
            pthread_mutex_unlock(&mon->lock);

            int connected = 0;
            int registered = 0;
            pthread_mutex_lock(&mon->clients->lock);
            connected = mon->clients->connected_count;
            registered = mon->clients->registered_count;
            pthread_mutex_unlock(&mon->clients->lock);

            QueueStats qstats;
            queue_get_stats(mon->queues, &qstats);

            unsigned long long delivered = 0;
            unsigned long long failed = 0;
            unsigned long long recipient_ops = 0;
            delivery_stats_snapshot(mon->delivery_stats, &delivered, &failed,
                                    &recipient_ops);

            if (mon->logger != NULL) {
                logger_log(
                    mon->logger, "MONITOR",
                    "connected=%d registered=%d queued=%d peak_queue=%d admitted=%llu "
                    "delivered=%llu failed=%llu dropped_client=%llu dropped_global=%llu",
                    connected, registered, qstats.current_global_count,
                    qstats.peak_global_count, qstats.admitted, delivered, failed,
                    qstats.dropped_client_full, qstats.dropped_global_full);
            }

            monitor_write_live_status(mon, 1);
            pthread_mutex_lock(&mon->lock);
        }
    }
    pthread_mutex_unlock(&mon->lock);
    return NULL;
}

int monitor_start(MonitorThread *mon, int interval_ms, unsigned int service_cost_us,
                  ClientManager *clients, QueueSystem *queues, Scheduler *scheduler,
                  MetricsCollector *metrics, const AIPredictor *ai_predictor,
                  DeliveryStats *delivery_stats, Logger *logger) {
    if (mon == NULL || interval_ms <= 0 || clients == NULL || queues == NULL ||
        scheduler == NULL || metrics == NULL || delivery_stats == NULL) {
        return LINKIT_ERR_INVALID;
    }

    memset(mon, 0, sizeof(*mon));
    mon->interval_ms = interval_ms;
    mon->service_cost_us = service_cost_us;
    mon->clients = clients;
    mon->queues = queues;
    mon->scheduler = scheduler;
    mon->metrics = metrics;
    mon->ai_predictor = ai_predictor;
    mon->delivery_stats = delivery_stats;
    mon->logger = logger;
    mon->running = 1;

    if (pthread_mutex_init(&mon->lock, NULL) != 0) {
        return LINKIT_ERR_MEMORY;
    }

    pthread_condattr_t attr;
    pthread_condattr_init(&attr);
    pthread_condattr_setclock(&attr, CLOCK_MONOTONIC);
    int cond_rc = pthread_cond_init(&mon->stop_cond, &attr);
    pthread_condattr_destroy(&attr);
    if (cond_rc != 0) {
        pthread_mutex_destroy(&mon->lock);
        return LINKIT_ERR_MEMORY;
    }

    monitor_write_live_status(mon, 1);

    if (pthread_create(&mon->thread, NULL, monitor_thread_fn, mon) != 0) {
        pthread_cond_destroy(&mon->stop_cond);
        pthread_mutex_destroy(&mon->lock);
        return LINKIT_ERR_MEMORY;
    }

    mon->started = 1;
    return LINKIT_OK;
}

void monitor_stop_and_join(MonitorThread *mon) {
    if (mon == NULL) {
        return;
    }
    if (mon->started) {
        pthread_mutex_lock(&mon->lock);
        mon->running = 0;
        pthread_cond_broadcast(&mon->stop_cond);
        pthread_mutex_unlock(&mon->lock);

        pthread_join(mon->thread, NULL);
        mon->started = 0;
    }
    pthread_cond_destroy(&mon->stop_cond);
    pthread_mutex_destroy(&mon->lock);
}
