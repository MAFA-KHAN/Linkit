#include "ai_predictor.h"
#include "features.h"
#include "scheduler.h"
#include "../ai/model_weights.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static void test_cold_start_and_weight_update(void) {
    AIPredictor pred;
    char err[256];
    assert(ai_predictor_load(&pred, "ai/model_metadata.json", err, sizeof(err)) ==
           LINKIT_OK);

    /* 1. Cold start uses all-zero vector through the exported preprocessing pipeline */
    double p0 = -1.0;
    double w0 = -1.0;
    assert(ai_predictor_cold_start(&pred, &p0, &w0) == LINKIT_OK);
    assert(p0 >= 0.0 && p0 <= 1.0);
    assert(w0 >= 0.20 && w0 <= 1.00);
    assert(fabs(p0 - AI_EXPORTED_COLD_START_PROB) < 1e-9);
    assert(fabs(w0 - AI_EXPORTED_COLD_START_WEIGHT) < 1e-9);
    assert(fabs(w0 - ai_fair_prob_to_weight(p0)) < 1e-12);

    /* 2. Initialize AI-Fair scheduler with cold-start weight for two new clients */
    QueueSystem qs;
    Scheduler sched;
    assert(queue_system_init(&qs, 2, 20, 40) == LINKIT_OK);
    assert(scheduler_init(&sched, 2, POLICY_FCFS, 10, 2) == LINKIT_OK);
    ai_fair_set_model_available(&sched.ai_fair, 1);
    assert(scheduler_set_policy(&sched, POLICY_AI_FAIR, err, sizeof(err)) == LINKIT_OK);

    ai_fair_set_client_prob(&sched.ai_fair, 0, p0);
    ai_fair_set_client_prob(&sched.ai_fair, 1, p0);
    assert(fabs(scheduler_get_client_effective_weight(&sched, 0, "HonestNew") - w0) < 1e-9);

    /* 3. Simulate honest client vs abusive spammer history updating weights dynamically */
    ClientFeatureHistory h_honest, h_spam;
    assert(features_history_init(&h_honest) == LINKIT_OK);
    assert(features_history_init(&h_spam) == LINKIT_OK);

    double f_honest[LINKIT_NUM_FEATURES];
    double f_spam[LINKIT_NUM_FEATURES];

    assert(features_history_add_and_extract(&h_honest, 1.0,
           "Hey team, checking the lab schedule.", f_honest) == LINKIT_OK);
    assert(features_history_add_and_extract(&h_honest, 3.5,
           "Did everyone run the unit tests today?", f_honest) == LINKIT_OK);

    for (int i = 0; i < 15; i++) {
        assert(features_history_add_and_extract(
                   &h_spam, 3.0 + 0.05 * i,
                   "BUY NOW LIMITED OFFER CLICK HERE!!!", f_spam) == LINKIT_OK);
    }

    double p_honest = ai_predictor_predict(&pred, f_honest);
    double p_spam = ai_predictor_predict(&pred, f_spam);
    double w_honest = ai_fair_prob_to_weight(p_honest);
    double w_spam = ai_fair_prob_to_weight(p_spam);

    assert(p_honest < 0.30);
    assert(p_spam > 0.70);
    assert(w_honest > w_spam);

    ai_fair_set_client_prob(&sched.ai_fair, 0, p_honest);
    ai_fair_set_client_prob(&sched.ai_fair, 1, p_spam);

    /* Verify AI-Fair scheduler reflects updated dynamic weights */
    assert(fabs(scheduler_get_client_effective_weight(&sched, 0, "HonestNew") - w_honest) < 1e-9);
    assert(fabs(scheduler_get_client_effective_weight(&sched, 1, "SpammerNew") - w_spam) < 1e-9);

    features_history_destroy(&h_honest);
    features_history_destroy(&h_spam);
    scheduler_destroy(&sched);
    queue_system_destroy(&qs);
    printf("[PASS] test_cold_start_and_weight_update (p0=%.4f w0=%.4f, "
           "p_honest=%.4f w_honest=%.4f, p_spam=%.4f w_spam=%.4f)\n",
           p0, w0, p_honest, w_honest, p_spam, w_spam);
}

int main(void) {
    test_cold_start_and_weight_update();
    printf("All cold-start AI tests passed.\n");
    return 0;
}
