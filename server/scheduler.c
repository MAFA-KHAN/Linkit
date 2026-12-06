#include "scheduler.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

const char *scheduler_policy_to_str(SchedulingPolicy policy) {
    switch (policy) {
    case POLICY_FCFS:
        return "FCFS";
    case POLICY_RR:
        return "RR";
    case POLICY_TOKEN_BUCKET:
        return "TOKEN_BUCKET";
    case POLICY_ORACLE:
        return "ORACLE";
    case POLICY_AI_FAIR:
        return "AI_FAIR";
    default:
        return "UNKNOWN";
    }
}

int scheduler_policy_from_str(const char *str, SchedulingPolicy *out_policy) {
    if (str == NULL || out_policy == NULL) {
        return LINKIT_ERR_INVALID;
    }
    if (strcmp(str, "FCFS") == 0) {
        *out_policy = POLICY_FCFS;
        return LINKIT_OK;
    }
    if (strcmp(str, "RR") == 0) {
        *out_policy = POLICY_RR;
        return LINKIT_OK;
    }
    if (strcmp(str, "TOKEN_BUCKET") == 0) {
        *out_policy = POLICY_TOKEN_BUCKET;
        return LINKIT_OK;
    }
    if (strcmp(str, "ORACLE") == 0) {
        *out_policy = POLICY_ORACLE;
        return LINKIT_OK;
    }
    if (strcmp(str, "AI_FAIR") == 0) {
        *out_policy = POLICY_AI_FAIR;
        return LINKIT_OK;
    }
    return LINKIT_ERR_INVALID;
}

int scheduler_init(Scheduler *sched, int max_clients, SchedulingPolicy initial_policy,
                   int token_capacity, int token_refill_rate) {
    if (sched == NULL || max_clients <= 0) {
        return LINKIT_ERR_INVALID;
    }
    memset(sched, 0, sizeof(*sched));
    sched->max_clients = max_clients;
    sched->active_policy = initial_policy;
    sched->rr_cursor = -1;
    sched->wdrr_cursor = -1;

    sched->wstates = calloc((size_t)max_clients, sizeof(WeightedClientState));
    if (sched->wstates == NULL) {
        return LINKIT_ERR_MEMORY;
    }
    for (int i = 0; i < max_clients; i++) {
        sched->wstates[i].weight = 1.0;
    }

    if (rate_limiter_init(&sched->rate_limiter, max_clients, token_capacity,
                          token_refill_rate) != LINKIT_OK) {
        free(sched->wstates);
        sched->wstates = NULL;
        return LINKIT_ERR_MEMORY;
    }

    if (ai_fair_init(&sched->ai_fair, max_clients) != LINKIT_OK) {
        rate_limiter_destroy(&sched->rate_limiter);
        free(sched->wstates);
        sched->wstates = NULL;
        return LINKIT_ERR_MEMORY;
    }

    if (pthread_mutex_init(&sched->lock, NULL) != 0) {
        ai_fair_destroy(&sched->ai_fair);
        rate_limiter_destroy(&sched->rate_limiter);
        free(sched->wstates);
        sched->wstates = NULL;
        return LINKIT_ERR_MEMORY;
    }

    return LINKIT_OK;
}

void scheduler_destroy(Scheduler *sched) {
    if (sched == NULL) {
        return;
    }
    oracle_free_labels(&sched->oracle_labels);
    ai_fair_destroy(&sched->ai_fair);
    rate_limiter_destroy(&sched->rate_limiter);
    free(sched->wstates);
    sched->wstates = NULL;
    pthread_mutex_destroy(&sched->lock);
    sched->max_clients = 0;
}

int scheduler_set_policy(Scheduler *sched, SchedulingPolicy new_policy,
                         char *err_buf, size_t err_buf_size) {
    if (sched == NULL) {
        return LINKIT_ERR_INVALID;
    }
    pthread_mutex_lock(&sched->lock);

    if (new_policy == POLICY_ORACLE && !sched->oracle_labels.loaded) {
        pthread_mutex_unlock(&sched->lock);
        if (err_buf && err_buf_size > 0) {
            snprintf(err_buf, err_buf_size,
                     "ORACLE policy unavailable: no valid label file loaded");
        }
        return LINKIT_ERR_INVALID;
    }

    if (new_policy == POLICY_AI_FAIR && !ai_fair_is_model_available(&sched->ai_fair)) {
        pthread_mutex_unlock(&sched->lock);
        if (err_buf && err_buf_size > 0) {
            snprintf(err_buf, err_buf_size,
                     "AI_FAIR policy unavailable: AI model is not loaded");
        }
        return LINKIT_ERR_INVALID;
    }

    sched->active_policy = new_policy;
    pthread_mutex_unlock(&sched->lock);
    return LINKIT_OK;
}

SchedulingPolicy scheduler_get_policy(Scheduler *sched) {
    if (sched == NULL) {
        return POLICY_FCFS;
    }
    pthread_mutex_lock(&sched->lock);
    SchedulingPolicy p = sched->active_policy;
    pthread_mutex_unlock(&sched->lock);
    return p;
}

void scheduler_reset_client(Scheduler *sched, int client_id) {
    if (sched == NULL || client_id < 0 || client_id >= sched->max_clients) {
        return;
    }
    pthread_mutex_lock(&sched->lock);
    sched->wstates[client_id].weight = 1.0;
    sched->wstates[client_id].deficit = 0.0;
    sched->wstates[client_id].has_pending_messages = 0;
    rate_limiter_reset_client(&sched->rate_limiter, client_id);
    ai_fair_reset_client(&sched->ai_fair, client_id, 0.0);
    pthread_mutex_unlock(&sched->lock);
}

double scheduler_get_client_effective_weight(Scheduler *sched, int client_id,
                                             const char *username) {
    if (sched == NULL || client_id < 0 || client_id >= sched->max_clients) {
        return 1.0;
    }
    pthread_mutex_lock(&sched->lock);
    double w = 1.0;
    if (sched->active_policy == POLICY_ORACLE) {
        w = oracle_weight_for_client(&sched->oracle_labels, client_id, username);
    } else if (sched->active_policy == POLICY_AI_FAIR) {
        w = ai_fair_weight_for_client(&sched->ai_fair, client_id, username);
    }
    pthread_mutex_unlock(&sched->lock);
    return w;
}

/* Shared Weighted Deficit Round Robin (WDRR) used by both Oracle and AI-Fair.
   Caller must hold qs->lock and sched->lock. */
int wdrr_select_client(Scheduler *sched, const QueueSystem *qs,
                       ClientWeightFn weight_fn, void *weight_ctx) {
    if (sched == NULL || qs == NULL || weight_fn == NULL || qs->max_clients <= 0) {
        return -1;
    }

    /* Reset deficit for clients whose queues became empty (inactive). */
    for (int i = 0; i < qs->max_clients; i++) {
        if (qs->client_queues[i].count <= 0) {
            sched->wstates[i].has_pending_messages = 0;
            sched->wstates[i].deficit = 0.0;
        }
    }

    /* Up to 7 rounds guarantees selection since minimum weight is 0.20 (5 visits = 1.0). */
    for (int round = 0; round < 7; round++) {
        int start = (sched->wdrr_cursor + 1) % qs->max_clients;
        for (int offset = 0; offset < qs->max_clients; offset++) {
            int idx = (start + offset) % qs->max_clients;
            const ClientQueue *cq = &qs->client_queues[idx];
            if (cq->count <= 0) {
                continue;
            }

            const char *sender = cq->items[cq->head].msg.sender;
            double weight = weight_fn(weight_ctx, idx, sender);
            if (weight < 0.20) {
                weight = 0.20;
            } else if (weight > 1.00) {
                weight = 1.00;
            }

            WeightedClientState *ws = &sched->wstates[idx];
            if (!ws->has_pending_messages) {
                ws->deficit = 0.0;
                ws->has_pending_messages = 1;
            }
            ws->weight = weight;
            ws->deficit += 1.0 * weight;

            if (ws->deficit + 1e-12 >= 1.0) {
                ws->deficit -= 1.0;
                if (ws->deficit < 0.0) {
                    ws->deficit = 0.0;
                }
                sched->wdrr_cursor = idx;
                return idx;
            }
        }
    }
    return -1;
}

int scheduler_pop_next(Scheduler *sched, QueueSystem *qs, Message *out_msg) {
    if (sched == NULL || qs == NULL || out_msg == NULL) {
        return LINKIT_ERR_INVALID;
    }

    pthread_mutex_lock(&qs->lock);

    while (1) {
        while (qs->global_count == 0 && !qs->shutting_down) {
            pthread_cond_wait(&qs->not_empty, &qs->lock);
        }

        if (qs->shutting_down && qs->global_count == 0) {
            pthread_mutex_unlock(&qs->lock);
            return LINKIT_ERR_NOT_FOUND;
        }

        int chosen = -1;
        long wait_ns = 0;

        pthread_mutex_lock(&sched->lock);
        SchedulingPolicy policy = sched->active_policy;

        switch (policy) {
        case POLICY_FCFS:
            chosen = fcfs_select_client(qs);
            break;
        case POLICY_RR:
            chosen = rr_select_client(qs, &sched->rr_cursor);
            break;
        case POLICY_TOKEN_BUCKET: {
            struct timespec now;
            clock_gettime(CLOCK_MONOTONIC, &now);
            chosen = rate_limiter_select_client(&sched->rate_limiter, qs, now, &wait_ns);
            break;
        }
        case POLICY_ORACLE:
            chosen = wdrr_select_client(sched, qs, oracle_weight_for_client,
                                        &sched->oracle_labels);
            break;
        case POLICY_AI_FAIR:
            chosen = wdrr_select_client(sched, qs, ai_fair_weight_for_client,
                                        &sched->ai_fair);
            break;
        default:
            chosen = fcfs_select_client(qs);
            break;
        }

        if (chosen >= 0) {
            int pop_rc = queue_pop_client_locked(qs, chosen, out_msg);
            if (pop_rc == LINKIT_OK && qs->client_queues[chosen].count == 0) {
                sched->wstates[chosen].has_pending_messages = 0;
                sched->wstates[chosen].deficit = 0.0;
            }
            pthread_mutex_unlock(&sched->lock);
            pthread_mutex_unlock(&qs->lock);
            return pop_rc;
        }

        pthread_mutex_unlock(&sched->lock);

        if (policy == POLICY_TOKEN_BUCKET && wait_ns > 0 && !qs->shutting_down) {
            struct timespec deadline;
            clock_gettime(CLOCK_MONOTONIC, &deadline);
            deadline.tv_sec += wait_ns / 1000000000L;
            deadline.tv_nsec += wait_ns % 1000000000L;
            if (deadline.tv_nsec >= 1000000000L) {
                deadline.tv_sec += 1;
                deadline.tv_nsec -= 1000000000L;
            }
            pthread_cond_timedwait(&qs->not_empty, &qs->lock, &deadline);
        } else {
            /* Defensive fallback if global_count changed unexpectedly */
            if (qs->shutting_down) {
                pthread_mutex_unlock(&qs->lock);
                return LINKIT_ERR_NOT_FOUND;
            }
        }
    }
}
