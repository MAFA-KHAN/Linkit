#include "server.h"
#include "admin.h"
#include "protocol.h"

#include <arpa/inet.h>
#include <errno.h>
#include <math.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

typedef struct {
    LinkitServer *srv;
    int client_id;
} ClientThreadArg;

static unsigned long long next_msg_id(LinkitServer *srv) {
    pthread_mutex_lock(&srv->id_lock);
    unsigned long long id = ++srv->next_message_id;
    pthread_mutex_unlock(&srv->id_lock);
    return id;
}

static void *client_reader_thread(void *arg) {
    ClientThreadArg *targ = (ClientThreadArg *)arg;
    LinkitServer *srv = targ->srv;
    int client_id = targ->client_id;
    free(targ);

    int fd = -1;
    pthread_mutex_lock(&srv->clients.lock);
    if (client_id >= 0 && client_id < srv->clients.max_clients &&
        srv->clients.slots[client_id].active) {
        fd = srv->clients.slots[client_id].fd;
    }
    pthread_mutex_unlock(&srv->clients.lock);

    if (fd < 0) {
        return NULL;
    }

    char line[LINKIT_MAX_LINE_LEN];
    char err_buf[256];
    char reply[LINKIT_MAX_LINE_LEN];

    client_send_line(&srv->clients, client_id,
                     "INFO Welcome to LINKIT. Please register with: REGISTER <username>");

    while (srv->running) {
        int rlen = protocol_recv_line(fd, line, sizeof(line));
        if (rlen == -1) {
            break;
        }
        if (rlen == -2) {
            client_send_line(&srv->clients, client_id, "ERR Line too long");
            continue;
        }
        if (rlen == 0) {
            continue;
        }

        ParsedCommand cmd;
        if (protocol_parse_command(line, srv->config.max_message_length, &cmd,
                                   err_buf, sizeof(err_buf)) != LINKIT_OK) {
            snprintf(reply, sizeof(reply), "ERR %s", err_buf);
            client_send_line(&srv->clients, client_id, reply);
            continue;
        }

        if (cmd.type == CMD_QUIT) {
            client_send_line(&srv->clients, client_id, "OK Goodbye");
            break;
        }

        if (cmd.type == CMD_REGISTER) {
            char existing[LINKIT_MAX_USERNAME_LEN];
            if (client_get_username(&srv->clients, client_id, existing, sizeof(existing)) ==
                LINKIT_OK) {
                snprintf(reply, sizeof(reply), "ERR Already registered as %s", existing);
                client_send_line(&srv->clients, client_id, reply);
                continue;
            }
            int rc = client_register(&srv->clients, client_id, cmd.target);
            if (rc == LINKIT_OK) {
                features_history_clear(&srv->client_histories[client_id]);
                scheduler_reset_client(&srv->scheduler, client_id);
                if (srv->ai_predictor.loaded) {
                    double p0 = 0.0;
                    double w0 = 1.0;
                    ai_predictor_cold_start(&srv->ai_predictor, &p0, &w0);
                    pthread_mutex_lock(&srv->scheduler.lock);
                    ai_fair_set_client_prob(&srv->scheduler.ai_fair, client_id, p0);
                    pthread_mutex_unlock(&srv->scheduler.lock);
                    logger_log(&srv->logger, "AI_COLD_START",
                               "client_id=%d user=%s p0=%.6f weight=%.4f",
                               client_id, cmd.target, p0, w0);
                }
                snprintf(reply, sizeof(reply), "OK Registered as %s", cmd.target);
                client_send_line(&srv->clients, client_id, reply);
                printf("[SERVER] Client #%d registered as '%s'\n", client_id, cmd.target);
                fflush(stdout);
                logger_log(&srv->logger, "CLIENT", "Registered client_id=%d user=%s",
                           client_id, cmd.target);
            } else if (rc == LINKIT_ERR_DUPLICATE) {
                client_send_line(&srv->clients, client_id,
                                 "ERR Username already in use");
            } else {
                client_send_line(&srv->clients, client_id,
                                 "ERR Registration failed");
            }
            continue;
        }

        char sender[LINKIT_MAX_USERNAME_LEN];
        if (client_get_username(&srv->clients, client_id, sender, sizeof(sender)) !=
            LINKIT_OK) {
            client_send_line(&srv->clients, client_id,
                             "ERR Please register first using REGISTER <username>");
            continue;
        }

        if (cmd.type == CMD_USERS) {
            char users_line[LINKIT_MAX_OUT_LINE_LEN];
            client_format_users(&srv->clients, users_line, sizeof(users_line));
            client_send_line(&srv->clients, client_id, users_line);
        } else if (cmd.type == CMD_ALL || cmd.type == CMD_MSG) {
            Message msg;
            memset(&msg, 0, sizeof(msg));
            msg.message_id = next_msg_id(srv);
            msg.sender_id = client_id;
            snprintf(msg.sender, sizeof(msg.sender), "%s", sender);
            if (cmd.type == CMD_ALL) {
                msg.is_public = 1;
                snprintf(msg.recipient, sizeof(msg.recipient), "*");
            } else {
                msg.is_public = 0;
                snprintf(msg.recipient, sizeof(msg.recipient), "%s", cmd.target);
            }
            snprintf(msg.content, sizeof(msg.content), "%s", cmd.content);
            clock_gettime(CLOCK_MONOTONIC, &msg.arrival_time);

            if (srv->ai_predictor.loaded) {
                double feats[LINKIT_NUM_FEATURES];
                double t_sec = features_timespec_to_sec(msg.arrival_time);
                if (features_history_add_and_extract(&srv->client_histories[client_id],
                                                     t_sec, msg.content,
                                                     feats) == LINKIT_OK) {
                    double prob = ai_predictor_predict(&srv->ai_predictor, feats);
                    pthread_mutex_lock(&srv->scheduler.lock);
                    double prev_prob =
                        ai_fair_get_client_prob(&srv->scheduler.ai_fair, client_id);
                    ai_fair_set_client_prob(&srv->scheduler.ai_fair, client_id, prob);
                    pthread_mutex_unlock(&srv->scheduler.lock);
                    if (fabs(prob - prev_prob) >= 0.10) {
                        logger_log(&srv->logger, "AI_UPDATE",
                                   "client_id=%d user=%s prob=%.4f->%.4f weight=%.4f->%.4f",
                                   client_id, sender, prev_prob, prob,
                                   ai_fair_prob_to_weight(prev_prob),
                                   ai_fair_prob_to_weight(prob));
                    }
                }
            }

            QueueDropReason drop_reason = DROP_NONE;
            int eq_rc = queue_enqueue(&srv->queues, client_id, &msg, &drop_reason);
            if (eq_rc == LINKIT_OK) {
                snprintf(reply, sizeof(reply), "OK Queued #%llu", msg.message_id);
                client_send_line(&srv->clients, client_id, reply);
            } else {
                ClientLabel lbl =
                    oracle_lookup_label(&srv->scheduler.oracle_labels, sender);
                metrics_record_drop(&srv->metrics, lbl);
                const char *reason_str = queue_drop_reason_str(drop_reason);
                logger_log(&srv->logger, "DROP",
                           "msg_id=%llu sender=%s reason=%s",
                           msg.message_id, sender, reason_str);
                snprintf(reply, sizeof(reply), "ERR Message rejected (%s)", reason_str);
                client_send_line(&srv->clients, client_id, reply);
            }
        }
    }

    char left_user[LINKIT_MAX_USERNAME_LEN];
    if (client_get_username(&srv->clients, client_id, left_user, sizeof(left_user)) ==
        LINKIT_OK) {
        printf("[SERVER] Client '%s' (#%d) disconnected\n", left_user, client_id);
        logger_log(&srv->logger, "CLIENT", "Disconnected client_id=%d user=%s",
                   client_id, left_user);
    } else {
        printf("[SERVER] Unregistered client #%d disconnected\n", client_id);
    }
    fflush(stdout);

    client_remove(&srv->clients, client_id);
    return NULL;
}

static void destroy_client_histories(LinkitServer *srv) {
    if (srv->client_histories != NULL) {
        for (int i = 0; i < srv->config.max_clients; i++) {
            features_history_destroy(&srv->client_histories[i]);
        }
        free(srv->client_histories);
        srv->client_histories = NULL;
    }
}

int server_init(LinkitServer *srv, const ServerConfig *cfg, const char *labels_path,
                const char *model_path, int model_explicit,
                const char *metrics_csv_path) {
    if (srv == NULL || cfg == NULL) {
        return LINKIT_ERR_INVALID;
    }
    memset(srv, 0, sizeof(*srv));
    srv->config = *cfg;
    srv->listen_fd = -1;
    srv->running = 0;
    ai_predictor_init(&srv->ai_predictor);
    if (labels_path != NULL) {
        snprintf(srv->labels_path, sizeof(srv->labels_path), "%s", labels_path);
    }
    if (model_path != NULL) {
        snprintf(srv->model_path, sizeof(srv->model_path), "%s", model_path);
    }
    if (metrics_csv_path != NULL) {
        snprintf(srv->metrics_csv_path, sizeof(srv->metrics_csv_path), "%s",
                 metrics_csv_path);
    }

    SchedulingPolicy initial_policy = POLICY_FCFS;
    if (scheduler_policy_from_str(cfg->default_policy, &initial_policy) != LINKIT_OK) {
        fprintf(stderr, "[SCHEDULER] Unknown policy '%s'\n", cfg->default_policy);
        return LINKIT_ERR_INVALID;
    }

    if (pthread_mutex_init(&srv->id_lock, NULL) != 0) {
        return LINKIT_ERR_MEMORY;
    }

    if (logger_init(&srv->logger, "logs/server.log") != LINKIT_OK) {
        pthread_mutex_destroy(&srv->id_lock);
        return LINKIT_ERR_IO;
    }

    if (client_manager_init(&srv->clients, cfg->max_clients) != LINKIT_OK) {
        logger_shutdown(&srv->logger);
        pthread_mutex_destroy(&srv->id_lock);
        return LINKIT_ERR_MEMORY;
    }

    srv->client_histories =
        calloc((size_t)cfg->max_clients, sizeof(ClientFeatureHistory));
    if (srv->client_histories == NULL) {
        client_manager_destroy(&srv->clients);
        logger_shutdown(&srv->logger);
        pthread_mutex_destroy(&srv->id_lock);
        return LINKIT_ERR_MEMORY;
    }
    for (int i = 0; i < cfg->max_clients; i++) {
        if (features_history_init(&srv->client_histories[i]) != LINKIT_OK) {
            for (int j = 0; j < i; j++) {
                features_history_destroy(&srv->client_histories[j]);
            }
            free(srv->client_histories);
            srv->client_histories = NULL;
            client_manager_destroy(&srv->clients);
            logger_shutdown(&srv->logger);
            pthread_mutex_destroy(&srv->id_lock);
            return LINKIT_ERR_MEMORY;
        }
    }

    if (queue_system_init(&srv->queues, cfg->max_clients,
                          cfg->per_client_queue_capacity,
                          cfg->global_queue_capacity) != LINKIT_OK) {
        destroy_client_histories(srv);
        client_manager_destroy(&srv->clients);
        logger_shutdown(&srv->logger);
        pthread_mutex_destroy(&srv->id_lock);
        return LINKIT_ERR_MEMORY;
    }

    if (scheduler_init(&srv->scheduler, cfg->max_clients, POLICY_FCFS,
                       cfg->token_bucket_capacity,
                       cfg->token_refill_rate) != LINKIT_OK) {
        queue_system_destroy(&srv->queues);
        destroy_client_histories(srv);
        client_manager_destroy(&srv->clients);
        logger_shutdown(&srv->logger);
        pthread_mutex_destroy(&srv->id_lock);
        return LINKIT_ERR_MEMORY;
    }

    int labels_loaded = 0;
    if (labels_path != NULL && labels_path[0] != '\0') {
        char err_buf[256];
        if (oracle_load_labels(&srv->scheduler.oracle_labels, labels_path, err_buf,
                               sizeof(err_buf)) != LINKIT_OK) {
            fprintf(stderr, "[LABELS] Error: %s\n", err_buf);
            scheduler_destroy(&srv->scheduler);
            queue_system_destroy(&srv->queues);
            destroy_client_histories(srv);
            client_manager_destroy(&srv->clients);
            logger_shutdown(&srv->logger);
            pthread_mutex_destroy(&srv->id_lock);
            return LINKIT_ERR_INVALID;
        }
        labels_loaded = 1;
    }

    if (model_path != NULL && model_path[0] != '\0' &&
        strcmp(model_path, "none") != 0) {
        char err_buf[256];
        if (ai_predictor_load(&srv->ai_predictor, model_path, err_buf,
                              sizeof(err_buf)) == LINKIT_OK) {
            ai_fair_set_model_available(&srv->scheduler.ai_fair, 1);
            logger_log(&srv->logger, "AI_MODEL",
                       "Loaded model='%s' cold_start_p0=%.6f cold_start_weight=%.4f",
                       model_path, srv->ai_predictor.cold_start_prob,
                       srv->ai_predictor.cold_start_weight);
        } else if (model_explicit) {
            fprintf(stderr, "[AI] Error: %s\n", err_buf);
            scheduler_destroy(&srv->scheduler);
            queue_system_destroy(&srv->queues);
            destroy_client_histories(srv);
            client_manager_destroy(&srv->clients);
            logger_shutdown(&srv->logger);
            pthread_mutex_destroy(&srv->id_lock);
            return LINKIT_ERR_INVALID;
        } else {
            fprintf(stderr, "[AI] Warning: %s (AI_FAIR disabled)\n", err_buf);
        }
    }

    char policy_err[256];
    if (scheduler_set_policy(&srv->scheduler, initial_policy, policy_err,
                             sizeof(policy_err)) != LINKIT_OK) {
        fprintf(stderr, "[SCHEDULER] Error: %s\n", policy_err);
        scheduler_destroy(&srv->scheduler);
        queue_system_destroy(&srv->queues);
        destroy_client_histories(srv);
        client_manager_destroy(&srv->clients);
        logger_shutdown(&srv->logger);
        pthread_mutex_destroy(&srv->id_lock);
        return LINKIT_ERR_INVALID;
    }

    if (delivery_stats_init(&srv->delivery_stats) != LINKIT_OK) {
        scheduler_destroy(&srv->scheduler);
        queue_system_destroy(&srv->queues);
        destroy_client_histories(srv);
        client_manager_destroy(&srv->clients);
        logger_shutdown(&srv->logger);
        pthread_mutex_destroy(&srv->id_lock);
        return LINKIT_ERR_MEMORY;
    }

    if (metrics_init(&srv->metrics, labels_loaded) != LINKIT_OK) {
        delivery_stats_destroy(&srv->delivery_stats);
        scheduler_destroy(&srv->scheduler);
        queue_system_destroy(&srv->queues);
        destroy_client_histories(srv);
        client_manager_destroy(&srv->clients);
        logger_shutdown(&srv->logger);
        pthread_mutex_destroy(&srv->id_lock);
        return LINKIT_ERR_MEMORY;
    }

    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        perror("socket");
        metrics_destroy(&srv->metrics);
        delivery_stats_destroy(&srv->delivery_stats);
        scheduler_destroy(&srv->scheduler);
        queue_system_destroy(&srv->queues);
        destroy_client_histories(srv);
        client_manager_destroy(&srv->clients);
        logger_shutdown(&srv->logger);
        pthread_mutex_destroy(&srv->id_lock);
        return LINKIT_ERR_IO;
    }

    int opt = 1;
    if (setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0) {
        perror("setsockopt");
        close(fd);
        metrics_destroy(&srv->metrics);
        delivery_stats_destroy(&srv->delivery_stats);
        scheduler_destroy(&srv->scheduler);
        queue_system_destroy(&srv->queues);
        destroy_client_histories(srv);
        client_manager_destroy(&srv->clients);
        logger_shutdown(&srv->logger);
        pthread_mutex_destroy(&srv->id_lock);
        return LINKIT_ERR_IO;
    }

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons((uint16_t)cfg->server_port);

    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("bind");
        close(fd);
        metrics_destroy(&srv->metrics);
        delivery_stats_destroy(&srv->delivery_stats);
        scheduler_destroy(&srv->scheduler);
        queue_system_destroy(&srv->queues);
        destroy_client_histories(srv);
        client_manager_destroy(&srv->clients);
        logger_shutdown(&srv->logger);
        pthread_mutex_destroy(&srv->id_lock);
        return LINKIT_ERR_IO;
    }

    if (listen(fd, 64) < 0) {
        perror("listen");
        close(fd);
        metrics_destroy(&srv->metrics);
        delivery_stats_destroy(&srv->delivery_stats);
        scheduler_destroy(&srv->scheduler);
        queue_system_destroy(&srv->queues);
        destroy_client_histories(srv);
        client_manager_destroy(&srv->clients);
        logger_shutdown(&srv->logger);
        pthread_mutex_destroy(&srv->id_lock);
        return LINKIT_ERR_IO;
    }

    if (worker_pool_start(&srv->workers, cfg->worker_threads, cfg->service_cost_us,
                          &srv->queues, &srv->scheduler, &srv->clients,
                          &srv->logger, &srv->delivery_stats,
                          &srv->metrics) != LINKIT_OK) {
        close(fd);
        metrics_destroy(&srv->metrics);
        delivery_stats_destroy(&srv->delivery_stats);
        scheduler_destroy(&srv->scheduler);
        queue_system_destroy(&srv->queues);
        destroy_client_histories(srv);
        client_manager_destroy(&srv->clients);
        logger_shutdown(&srv->logger);
        pthread_mutex_destroy(&srv->id_lock);
        return LINKIT_ERR_MEMORY;
    }

    if (monitor_start(&srv->monitor, cfg->monitor_interval_ms, cfg->service_cost_us,
                      &srv->clients, &srv->queues, &srv->scheduler, &srv->metrics,
                      &srv->ai_predictor, &srv->delivery_stats,
                      &srv->logger) != LINKIT_OK) {
        queue_system_shutdown(&srv->queues);
        worker_pool_stop_and_join(&srv->workers);
        close(fd);
        metrics_destroy(&srv->metrics);
        delivery_stats_destroy(&srv->delivery_stats);
        scheduler_destroy(&srv->scheduler);
        queue_system_destroy(&srv->queues);
        destroy_client_histories(srv);
        client_manager_destroy(&srv->clients);
        logger_shutdown(&srv->logger);
        pthread_mutex_destroy(&srv->id_lock);
        return LINKIT_ERR_MEMORY;
    }

    srv->listen_fd = fd;
    logger_log(&srv->logger, "SERVER",
               "Started on port=%d workers=%d per_client_cap=%d global_cap=%d "
               "service_cost_us=%u policy=%s labels=%s model=%s",
               cfg->server_port, cfg->worker_threads, cfg->per_client_queue_capacity,
               cfg->global_queue_capacity, cfg->service_cost_us,
               scheduler_policy_to_str(initial_policy),
               labels_loaded ? labels_path : "none",
               srv->ai_predictor.loaded ? model_path : "unavailable");
    return LINKIT_OK;
}

int server_run(LinkitServer *srv) {
    if (srv == NULL || srv->listen_fd < 0) {
        return LINKIT_ERR_INVALID;
    }

    srv->running = 1;
    printf("[SERVER] Listening on port %d (max_clients=%d, workers=%d, policy=%s, "
           "service_cost_us=%u, labels=%s, ai_model=%s)\n",
           srv->config.server_port, srv->config.max_clients,
           srv->config.worker_threads,
           scheduler_policy_to_str(scheduler_get_policy(&srv->scheduler)),
           srv->config.service_cost_us,
           srv->scheduler.oracle_labels.loaded ? srv->labels_path : "unavailable",
           srv->ai_predictor.loaded ? srv->model_path : "unavailable");
    fflush(stdout);

    AdminConsole admin;
    admin_console_start(&admin, srv);

    while (srv->running) {
        fd_set readfds;
        FD_ZERO(&readfds);
        FD_SET(srv->listen_fd, &readfds);

        struct timeval tv;
        tv.tv_sec = 0;
        tv.tv_usec = 250000;

        int ready = select(srv->listen_fd + 1, &readfds, NULL, NULL, &tv);
        if (ready < 0) {
            if (errno == EINTR) {
                continue;
            }
            perror("select");
            break;
        }
        if (ready == 0) {
            continue;
        }

        struct sockaddr_in client_addr;
        socklen_t addr_len = sizeof(client_addr);
        int client_fd = accept(srv->listen_fd, (struct sockaddr *)&client_addr, &addr_len);
        if (client_fd < 0) {
            if (errno == EINTR || !srv->running) {
                continue;
            }
            perror("accept");
            continue;
        }

        char ip_buf[INET_ADDRSTRLEN] = "unknown";
        inet_ntop(AF_INET, &client_addr.sin_addr, ip_buf, sizeof(ip_buf));
        char addr_str[64];
        snprintf(addr_str, sizeof(addr_str), "%s:%u", ip_buf,
                 (unsigned int)ntohs(client_addr.sin_port));

        int client_id = -1;
        int rc = client_add(&srv->clients, client_fd, addr_str, &client_id);
        if (rc == LINKIT_ERR_FULL) {
            protocol_send_line(client_fd, "ERR Server is at maximum client capacity");
            close(client_fd);
            continue;
        } else if (rc != LINKIT_OK) {
            close(client_fd);
            continue;
        }

        ClientThreadArg *targ = malloc(sizeof(ClientThreadArg));
        if (targ == NULL) {
            client_remove(&srv->clients, client_id);
            continue;
        }
        targ->srv = srv;
        targ->client_id = client_id;

        pthread_t tid;
        if (pthread_create(&tid, NULL, client_reader_thread, targ) != 0) {
            free(targ);
            client_remove(&srv->clients, client_id);
            continue;
        }
        client_set_thread(&srv->clients, client_id, tid);
        printf("[SERVER] Accepted connection #%d from %s\n", client_id, addr_str);
        fflush(stdout);
    }

    printf("[SERVER] Shutting down...\n");
    fflush(stdout);

    admin_console_stop_and_join(&admin);

    /* 1. Stop client reader threads so no new messages enter queues. */
    client_disconnect_all(&srv->clients);
    client_join_all_threads(&srv->clients);

    /* 2. Stop monitor thread. */
    monitor_stop_and_join(&srv->monitor);

    /* 3. Wake and join worker pool (pending unstarted messages discarded & counted). */
    queue_system_shutdown(&srv->queues);
    worker_pool_stop_and_join(&srv->workers);

    monitor_write_live_status(&srv->monitor, 0);

    QueueStats qstats;
    queue_get_stats(&srv->queues, &qstats);
    MetricsSummary msum;
    metrics_compute_summary(&srv->metrics, &msum);

    logger_log(&srv->logger, "SHUTDOWN",
               "policy=%s admitted=%llu delivered=%llu failed=%llu dropped_client=%llu "
               "dropped_global=%llu discarded_shutdown=%llu peak_queue=%d "
               "throughput=%.2f median_lat_ms=%.3f p95_lat_ms=%.3f mean_wait_ms=%.3f "
               "abusive_share=%.4f",
               scheduler_policy_to_str(scheduler_get_policy(&srv->scheduler)),
               qstats.admitted, msum.total_delivered, msum.total_failed,
               qstats.dropped_client_full, qstats.dropped_global_full,
               qstats.discarded_shutdown, qstats.peak_global_count,
               msum.throughput_msgs_per_sec, msum.median_latency_ms,
               msum.p95_latency_ms, msum.mean_queue_wait_ms,
               msum.abusive_service_share);

    if (srv->metrics_csv_path[0] != '\0') {
        if (metrics_export_csv(&srv->metrics, srv->metrics_csv_path) != LINKIT_OK) {
            fprintf(stderr, "[METRICS] Failed to write '%s'\n", srv->metrics_csv_path);
        }
    }

    /* 4. Close pipe and reap logger child process with waitpid(). */
    logger_shutdown(&srv->logger);
    return LINKIT_OK;
}

void server_request_stop(LinkitServer *srv) {
    if (srv == NULL) {
        return;
    }
    srv->running = 0;
}

void server_destroy(LinkitServer *srv) {
    if (srv == NULL) {
        return;
    }
    if (srv->listen_fd >= 0) {
        close(srv->listen_fd);
        srv->listen_fd = -1;
    }
    metrics_destroy(&srv->metrics);
    delivery_stats_destroy(&srv->delivery_stats);
    scheduler_destroy(&srv->scheduler);
    queue_system_destroy(&srv->queues);
    destroy_client_histories(srv);
    client_manager_destroy(&srv->clients);
    pthread_mutex_destroy(&srv->id_lock);
}
