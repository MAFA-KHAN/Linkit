#ifndef LINKIT_SCHEDULER_H
#define LINKIT_SCHEDULER_H

#include "client.h"
#include "queue.h"
#include "rate_limiter.h"
#include <pthread.h>

typedef enum {
    POLICY_FCFS = 0,
    POLICY_RR,
    POLICY_TOKEN_BUCKET,
    POLICY_ORACLE,
    POLICY_AI_FAIR
} SchedulingPolicy;

typedef enum {
    LABEL_UNKNOWN = 0,
    LABEL_HONEST = 1,
    LABEL_ABUSIVE = 2
} ClientLabel;

typedef struct {
    double weight;
    double deficit;
    int has_pending_messages;
} WeightedClientState;

typedef double (*ClientWeightFn)(void *ctx, int client_id, const char *username);

typedef struct {
    char username[LINKIT_MAX_USERNAME_LEN];
    ClientLabel label;
} LabelEntry;

typedef struct {
    LabelEntry *entries;
    int count;
    int capacity;
    int loaded;
} OracleLabels;

typedef struct {
    double *client_probs;
    int max_clients;
    int model_available;
} AIFairState;

typedef struct {
    SchedulingPolicy active_policy;
    int max_clients;
    int rr_cursor;
    int wdrr_cursor;
    WeightedClientState *wstates;
    RateLimiter rate_limiter;
    OracleLabels oracle_labels;
    AIFairState ai_fair;
    /* Lock ordering: always acquire QueueSystem.lock before Scheduler.lock. */
    pthread_mutex_t lock;
} Scheduler;

/* Policy name conversions */
const char *scheduler_policy_to_str(SchedulingPolicy policy);
int scheduler_policy_from_str(const char *str, SchedulingPolicy *out_policy);

/* Scheduler lifecycle */
int scheduler_init(Scheduler *sched, int max_clients, SchedulingPolicy initial_policy,
                   int token_capacity, int token_refill_rate);
void scheduler_destroy(Scheduler *sched);

/* Policy & client state management */
int scheduler_set_policy(Scheduler *sched, SchedulingPolicy new_policy,
                         char *err_buf, size_t err_buf_size);
SchedulingPolicy scheduler_get_policy(Scheduler *sched);
void scheduler_reset_client(Scheduler *sched, int client_id);
double scheduler_get_client_effective_weight(Scheduler *sched, int client_id,
                                             const char *username);

/* Blocking dequeue according to active scheduling policy */
int scheduler_pop_next(Scheduler *sched, QueueSystem *qs, Message *out_msg);

/* Shared WDRR selection helper (called by Oracle & AI-Fair with qs->lock held) */
int wdrr_select_client(Scheduler *sched, const QueueSystem *qs,
                       ClientWeightFn weight_fn, void *weight_ctx);

/* Policy-specific selectors (called with qs->lock held) */
int fcfs_select_client(const QueueSystem *qs);
int rr_select_client(const QueueSystem *qs, int *cursor);

/* Oracle label API (server/oracle.c) */
int oracle_load_labels(OracleLabels *ol, const char *path, char *err_buf,
                       size_t err_buf_size);
void oracle_free_labels(OracleLabels *ol);
ClientLabel oracle_lookup_label(const OracleLabels *ol, const char *username);
double oracle_label_to_weight(ClientLabel label);
double oracle_weight_for_client(void *ctx, int client_id, const char *username);

/* AI-Fair weight API (server/ai_fair.c) */
int ai_fair_init(AIFairState *af, int max_clients);
void ai_fair_destroy(AIFairState *af);
double ai_fair_prob_to_weight(double abusive_prob);
void ai_fair_set_model_available(AIFairState *af, int available);
int ai_fair_is_model_available(const AIFairState *af);
void ai_fair_set_client_prob(AIFairState *af, int client_id, double prob);
double ai_fair_get_client_prob(const AIFairState *af, int client_id);
void ai_fair_reset_client(AIFairState *af, int client_id, double default_prob);
double ai_fair_weight_for_client(void *ctx, int client_id, const char *username);

#endif /* LINKIT_SCHEDULER_H */
