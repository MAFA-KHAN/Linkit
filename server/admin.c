#include "admin.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

static char *trim_cmd(char *s) {
    while (*s != '\0' && isspace((unsigned char)*s)) {
        s++;
    }
    if (*s == '\0') {
        return s;
    }
    char *end = s + strlen(s) - 1;
    while (end > s && isspace((unsigned char)*end)) {
        *end-- = '\0';
    }
    return s;
}

static void print_admin_help(FILE *out) {
    fprintf(out, "Admin Console Commands:\n");
    fprintf(out, "  stats                  Show server, queue, and latency statistics\n");
    fprintf(out, "  clients                List online clients, labels, and weights\n");
    fprintf(out, "  kick <username>        Disconnect a connected client\n");
    fprintf(out, "  policy                 Show current scheduling policy\n");
    fprintf(out, "  policy <NAME>          Switch policy (FCFS, RR, TOKEN_BUCKET, ORACLE, AI_FAIR)\n");
    fprintf(out, "  help                   Show this help\n");
    fprintf(out, "  quit                   Stop the server gracefully\n");
}

int admin_execute_command(LinkitServer *srv, const char *line, FILE *out) {
    if (srv == NULL || line == NULL || out == NULL) {
        return 0;
    }
    char buf[256];
    snprintf(buf, sizeof(buf), "%s", line);
    char *cmd = trim_cmd(buf);
    if (*cmd == '\0') {
        return 0;
    }

    if (strcmp(cmd, "help") == 0) {
        print_admin_help(out);
    } else if (strcmp(cmd, "quit") == 0) {
        fprintf(out, "[ADMIN] Requesting graceful shutdown...\n");
        fflush(out);
        server_request_stop(srv);
        return 1;
    } else if (strcmp(cmd, "policy") == 0) {
        SchedulingPolicy p = scheduler_get_policy(&srv->scheduler);
        fprintf(out, "[ADMIN] Active policy: %s\n", scheduler_policy_to_str(p));
    } else if (strncmp(cmd, "policy ", 7) == 0) {
        char *pname = trim_cmd(cmd + 7);
        SchedulingPolicy new_p;
        if (scheduler_policy_from_str(pname, &new_p) != LINKIT_OK) {
            fprintf(out, "[ADMIN ERROR] Invalid policy '%s'. Choose FCFS, RR, TOKEN_BUCKET, ORACLE, AI_FAIR.\n",
                    pname);
        } else {
            char err[256];
            if (scheduler_set_policy(&srv->scheduler, new_p, err, sizeof(err)) !=
                LINKIT_OK) {
                fprintf(out, "[ADMIN ERROR] %s\n", err);
            } else {
                fprintf(out, "[ADMIN] Scheduling policy switched to %s\n",
                        scheduler_policy_to_str(new_p));
                logger_log(&srv->logger, "ADMIN", "Policy switched to %s",
                           scheduler_policy_to_str(new_p));
            }
        }
    } else if (strcmp(cmd, "stats") == 0) {
        int connected = 0, registered = 0;
        pthread_mutex_lock(&srv->clients.lock);
        connected = srv->clients.connected_count;
        registered = srv->clients.registered_count;
        pthread_mutex_unlock(&srv->clients.lock);

        QueueStats qstats;
        queue_get_stats(&srv->queues, &qstats);
        MetricsSummary msum;
        metrics_compute_summary(&srv->metrics, &msum);
        SchedulingPolicy p = scheduler_get_policy(&srv->scheduler);

        fprintf(out, "=== LINKIT Server Stats ===\n");
        fprintf(out, "  Active policy      : %s\n", scheduler_policy_to_str(p));
        if (srv->ai_predictor.loaded) {
            fprintf(out, "  AI model           : loaded (cold_start p0=%.4f, w0=%.4f)\n",
                    srv->ai_predictor.cold_start_prob,
                    srv->ai_predictor.cold_start_weight);
        } else {
            fprintf(out, "  AI model           : unavailable\n");
        }
        fprintf(out, "  Service cost (us)  : %u\n", srv->config.service_cost_us);
        fprintf(out, "  Clients            : %d connected (%d registered)\n",
                connected, registered);
        fprintf(out, "  Queue depth / peak : %d / %d (global cap %d)\n",
                qstats.current_global_count, qstats.peak_global_count,
                srv->config.global_queue_capacity);
        fprintf(out, "  Admitted / Dropped : %llu / %llu (client=%llu, global=%llu)\n",
                qstats.admitted,
                qstats.dropped_client_full + qstats.dropped_global_full,
                qstats.dropped_client_full, qstats.dropped_global_full);
        fprintf(out, "  Delivered / Failed : %llu / %llu (recipient_ops=%llu)\n",
                msum.total_delivered, msum.total_failed, msum.total_recipient_ops);
        fprintf(out, "  Throughput         : %.2f msgs/s (over %.2fs)\n",
                msum.throughput_msgs_per_sec, msum.elapsed_seconds);
        fprintf(out, "  Latency (ms)       : mean=%.3f median=%.3f p95=%.3f queue_wait=%.3f\n",
                msum.mean_latency_ms, msum.median_latency_ms, msum.p95_latency_ms,
                msum.mean_queue_wait_ms);
        if (msum.labels_available) {
            fprintf(out, "  Honest / Abusive   : %llu / %llu delivered (abusive_share=%.2f%%)\n",
                    msum.honest_delivered, msum.abusive_delivered,
                    msum.abusive_service_share >= 0.0
                        ? msum.abusive_service_share * 100.0
                        : 0.0);
        } else {
            fprintf(out, "  Honest / Abusive   : unavailable (no label file loaded)\n");
        }
        fprintf(out, "===========================\n");
    } else if (strcmp(cmd, "clients") == 0) {
        fprintf(out, "=== Connected Clients ===\n");
        pthread_mutex_lock(&srv->clients.lock);
        int shown = 0;
        for (int i = 0; i < srv->clients.max_clients; i++) {
            const ClientSlot *slot = &srv->clients.slots[i];
            if (slot->active) {
                const char *uname = slot->registered ? slot->username : "(unregistered)";
                ClientLabel lbl =
                    slot->registered
                        ? oracle_lookup_label(&srv->scheduler.oracle_labels, uname)
                        : LABEL_UNKNOWN;
                const char *lbl_str = (lbl == LABEL_HONEST)
                                          ? "honest"
                                          : (lbl == LABEL_ABUSIVE ? "abusive" : "unavailable");
                double w = slot->registered
                               ? scheduler_get_client_effective_weight(
                                     &srv->scheduler, i, uname)
                               : 0.0;
                if (slot->registered && srv->ai_predictor.loaded) {
                    pthread_mutex_lock(&srv->scheduler.lock);
                    double ai_p = ai_fair_get_client_prob(&srv->scheduler.ai_fair, i);
                    pthread_mutex_unlock(&srv->scheduler.lock);
                    double ai_w = ai_fair_prob_to_weight(ai_p);
                    fprintf(out,
                            "  #%d %-18s addr=%-21s label=%-11s ai_prob=%.4f ai_weight=%.4f active_weight=%.2f\n",
                            i, uname, slot->addr_str, lbl_str, ai_p, ai_w, w);
                } else {
                    fprintf(out,
                            "  #%d %-18s addr=%-21s label=%-11s ai_prob=unavailable active_weight=%.2f\n",
                            i, uname, slot->addr_str, lbl_str, w);
                }
                shown++;
            }
        }
        if (shown == 0) {
            fprintf(out, "  (none)\n");
        }
        pthread_mutex_unlock(&srv->clients.lock);
        fprintf(out, "=========================\n");
    } else if (strncmp(cmd, "kick ", 5) == 0) {
        char *target = trim_cmd(cmd + 5);
        int target_id = -1;
        pthread_mutex_lock(&srv->clients.lock);
        for (int i = 0; i < srv->clients.max_clients; i++) {
            if (srv->clients.slots[i].active && srv->clients.slots[i].registered &&
                strcmp(srv->clients.slots[i].username, target) == 0) {
                target_id = i;
                break;
            }
        }
        if (target_id >= 0 && srv->clients.slots[target_id].fd >= 0) {
            shutdown(srv->clients.slots[target_id].fd, SHUT_RDWR);
        }
        pthread_mutex_unlock(&srv->clients.lock);

        if (target_id >= 0) {
            fprintf(out, "[ADMIN] Kicked '%s' (slot #%d)\n", target, target_id);
            logger_log(&srv->logger, "ADMIN", "Kicked user=%s slot=%d", target, target_id);
        } else {
            fprintf(out, "[ADMIN ERROR] User '%s' not found\n", target);
        }
    } else {
        fprintf(out, "[ADMIN ERROR] Unknown command '%s'. Type 'help'.\n", cmd);
    }

    fflush(out);
    return 0;
}

static void *admin_console_thread(void *arg) {
    AdminConsole *admin = (AdminConsole *)arg;
    LinkitServer *srv = admin->srv;

    if (isatty(STDIN_FILENO)) {
        printf("[ADMIN] Local console ready. Type 'help' for commands.\n");
        fflush(stdout);
    }

    char line[256];
    while (srv->running) {
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(STDIN_FILENO, &rfds);
        struct timeval tv = {.tv_sec = 0, .tv_usec = 200000};

        int ready = select(STDIN_FILENO + 1, &rfds, NULL, NULL, &tv);
        if (ready < 0) {
            if (errno == EINTR) {
                continue;
            }
            break;
        }
        if (ready == 0) {
            continue;
        }

        if (fgets(line, sizeof(line), stdin) == NULL) {
            /* EOF on non-interactive stdin (e.g., background/test run): stop admin
               console quietly without shutting down the server. */
            break;
        }

        if (admin_execute_command(srv, line, stdout) != 0) {
            break;
        }
    }
    return NULL;
}

int admin_console_start(AdminConsole *admin, LinkitServer *srv) {
    if (admin == NULL || srv == NULL) {
        return LINKIT_ERR_INVALID;
    }
    memset(admin, 0, sizeof(*admin));
    admin->srv = srv;
    if (pthread_create(&admin->thread, NULL, admin_console_thread, admin) != 0) {
        return LINKIT_ERR_MEMORY;
    }
    admin->started = 1;
    return LINKIT_OK;
}

void admin_console_stop_and_join(AdminConsole *admin) {
    if (admin == NULL || !admin->started) {
        return;
    }
    pthread_join(admin->thread, NULL);
    admin->started = 0;
}
