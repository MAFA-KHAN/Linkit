#include "scheduler.h"

#include <stdlib.h>
#include <string.h>

int ai_fair_init(AIFairState *af, int max_clients) {
    if (af == NULL || max_clients <= 0) {
        return LINKIT_ERR_INVALID;
    }
    memset(af, 0, sizeof(*af));
    af->client_probs = calloc((size_t)max_clients, sizeof(double));
    if (af->client_probs == NULL) {
        return LINKIT_ERR_MEMORY;
    }
    af->max_clients = max_clients;
    af->model_available = 0;
    return LINKIT_OK;
}

void ai_fair_destroy(AIFairState *af) {
    if (af == NULL) {
        return;
    }
    free(af->client_probs);
    af->client_probs = NULL;
    af->max_clients = 0;
    af->model_available = 0;
}

double ai_fair_prob_to_weight(double abusive_prob) {
    if (abusive_prob < 0.0) {
        abusive_prob = 0.0;
    } else if (abusive_prob > 1.0) {
        abusive_prob = 1.0;
    }
    double weight = 1.0 - (0.8 * abusive_prob);
    if (weight < 0.20) {
        weight = 0.20;
    } else if (weight > 1.00) {
        weight = 1.00;
    }
    return weight;
}

void ai_fair_set_model_available(AIFairState *af, int available) {
    if (af == NULL) {
        return;
    }
    af->model_available = available ? 1 : 0;
}

int ai_fair_is_model_available(const AIFairState *af) {
    if (af == NULL) {
        return 0;
    }
    return af->model_available;
}

void ai_fair_set_client_prob(AIFairState *af, int client_id, double prob) {
    if (af == NULL || af->client_probs == NULL || client_id < 0 ||
        client_id >= af->max_clients) {
        return;
    }
    if (prob < 0.0) prob = 0.0;
    if (prob > 1.0) prob = 1.0;
    af->client_probs[client_id] = prob;
}

double ai_fair_get_client_prob(const AIFairState *af, int client_id) {
    if (af == NULL || af->client_probs == NULL || client_id < 0 ||
        client_id >= af->max_clients) {
        return 0.0;
    }
    return af->client_probs[client_id];
}

void ai_fair_reset_client(AIFairState *af, int client_id, double default_prob) {
    ai_fair_set_client_prob(af, client_id, default_prob);
}

double ai_fair_weight_for_client(void *ctx, int client_id, const char *username) {
    (void)username;
    const AIFairState *af = (const AIFairState *)ctx;
    double prob = ai_fair_get_client_prob(af, client_id);
    return ai_fair_prob_to_weight(prob);
}
