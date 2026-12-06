#include "ai_predictor.h"
#include "features.h"
#include "scheduler.h"
#include "../ai/model_weights.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void test_feature_edge_cases(void) {
    double f[LINKIT_NUM_FEATURES];

    /* 1. Empty history */
    features_extract(NULL, 0, 10.0, f);
    for (int i = 0; i < LINKIT_NUM_FEATURES; i++) {
        assert(fabs(f[i]) < 1e-12);
    }

    /* 2. Single message */
    FeatureHistoryEntry single[1] = {{10.0, "hello"}};
    features_extract(single, 1, 10.0, f);
    assert(fabs(f[0] - 1.0) < 1e-12);
    assert(fabs(f[1] - 1.0) < 1e-12);
    assert(fabs(f[2] - 0.0) < 1e-12);
    assert(fabs(f[3] - 0.0) < 1e-12);
    assert(fabs(f[4] - 0.0) < 1e-12);
    assert(fabs(f[5] - 5.0) < 1e-12);

    /* 3. Boundary timestamps: (t-5, t] and (t-1, t] at t=10.0 */
    FeatureHistoryEntry bounds[5] = {
        {5.0, "old_excl"},   /* exactly t - 5.0 -> excluded */
        {5.001, "in_5s"},    /* included in 5s only */
        {9.0, "at_t_minus1"},/* exactly t - 1.0 -> included in 5s, excluded from 1s */
        {9.5, "in_1s_a"},    /* included in both */
        {10.0, "at_t"}       /* exactly t -> included in both */
    };
    features_extract(bounds, 5, 10.0, f);
    assert(fabs(f[0] - 2.0) < 1e-12); /* 9.5, 10.0 */
    assert(fabs(f[1] - 4.0) < 1e-12); /* 5.001, 9.0, 9.5, 10.0 */

    /* 4. Duplicate whitespace trimming + case preservation + identical timestamps */
    FeatureHistoryEntry dups[4] = {
        {10.0, "  Spam  "},
        {10.0, "Spam"},
        {10.0, "spam"},
        {10.0, "\tSpam\n"}
    };
    features_extract(dups, 4, 10.0, f);
    assert(fabs(f[0] - 4.0) < 1e-12);
    assert(fabs(f[1] - 4.0) < 1e-12);
    assert(fabs(f[2] - 0.0) < 1e-12);
    assert(fabs(f[3] - 0.0) < 1e-12);
    /* "  Spam  " (unique), "Spam" (dup), "spam" (unique case!), "\tSpam\n" (dup) => 2/4 = 0.5 */
    assert(fabs(f[4] - 0.5) < 1e-12);

    /* 5. Empty message content */
    FeatureHistoryEntry empty_msg[2] = {
        {9.0, ""},
        {9.5, ""}
    };
    features_extract(empty_msg, 2, 10.0, f);
    assert(fabs(f[4] - 0.5) < 1e-12);
    assert(fabs(f[5] - 0.0) < 1e-12);

    printf("[PASS] test_feature_edge_cases\n");
}

static void test_model_load_and_header_parity(void) {
    AIPredictor pred;
    char err[256];

    /* Missing model file must fail cleanly */
    assert(ai_predictor_load(&pred, "ai/does_not_exist.json", err, sizeof(err)) ==
           LINKIT_ERR_IO);
    assert(pred.loaded == 0);

    /* Load actual exported metadata */
    assert(ai_predictor_load(&pred, "ai/model_metadata.json", err, sizeof(err)) ==
           LINKIT_OK);
    assert(pred.loaded == 1);
    assert(fabs(pred.intercept - AI_EXPORTED_INTERCEPT) < 1e-12);
    assert(fabs(pred.cold_start_prob - AI_EXPORTED_COLD_START_PROB) < 1e-9);
    assert(fabs(pred.cold_start_weight - AI_EXPORTED_COLD_START_WEIGHT) < 1e-9);

    for (int i = 0; i < LINKIT_NUM_FEATURES; i++) {
        assert(fabs(pred.scaler_mean[i] - AI_EXPORTED_SCALER_MEAN[i]) < 1e-12);
        assert(fabs(pred.scaler_scale[i] - AI_EXPORTED_SCALER_SCALE[i]) < 1e-12);
        assert(fabs(pred.coefficients[i] - AI_EXPORTED_COEFFICIENTS[i]) < 1e-12);
    }

    printf("[PASS] test_model_load_and_header_parity\n");
}

/* Stdin evaluation mode for Python/C parity tests:
   Input format per test case:
     CASE <ref_time> <count>
     <ts>|<content>   (repeated <count> times)
   Output format:
     RAW <f0> <f1> <f2> <f3> <f4> <f5>
     SCALED <s0> <s1> <s2> <s3> <s4> <s5>
     PRED <prob> <weight>
*/
static int run_eval_stdin(void) {
    AIPredictor pred;
    char err[256];
    if (ai_predictor_load(&pred, "ai/model_metadata.json", err, sizeof(err)) !=
        LINKIT_OK) {
        fprintf(stderr, "Failed to load model: %s\n", err);
        return 1;
    }

    char line[4096];
    while (fgets(line, sizeof(line), stdin) != NULL) {
        double ref_time = 0.0;
        int count = 0;
        if (sscanf(line, "CASE %lf %d", &ref_time, &count) != 2) {
            continue;
        }
        FeatureHistoryEntry *entries = NULL;
        if (count > 0) {
            entries = calloc((size_t)count, sizeof(FeatureHistoryEntry));
            assert(entries != NULL);
            for (int i = 0; i < count; i++) {
                assert(fgets(line, sizeof(line), stdin) != NULL);
                line[strcspn(line, "\r\n")] = '\0';
                char *sep = strchr(line, '|');
                assert(sep != NULL);
                *sep = '\0';
                entries[i].timestamp_sec = strtod(line, NULL);
                size_t clen = strlen(sep + 1);
                entries[i].content = malloc(clen + 1);
                assert(entries[i].content != NULL);
                memcpy(entries[i].content, sep + 1, clen + 1);
            }
        }

        double raw[LINKIT_NUM_FEATURES];
        double scaled[LINKIT_NUM_FEATURES];
        double prob = 0.0;
        features_extract(entries, count, ref_time, raw);
        assert(ai_predictor_transform_and_predict(&pred, raw, scaled, &prob) ==
               LINKIT_OK);
        double weight = ai_fair_prob_to_weight(prob);

        printf("RAW %.12g %.12g %.12g %.12g %.12g %.12g\n",
               raw[0], raw[1], raw[2], raw[3], raw[4], raw[5]);
        printf("SCALED %.12g %.12g %.12g %.12g %.12g %.12g\n",
               scaled[0], scaled[1], scaled[2], scaled[3], scaled[4], scaled[5]);
        printf("PRED %.12g %.12g\n", prob, weight);
        fflush(stdout);

        if (entries != NULL) {
            for (int i = 0; i < count; i++) {
                free(entries[i].content);
            }
            free(entries);
        }
    }
    return 0;
}

int main(int argc, char *argv[]) {
    if (argc == 2 && strcmp(argv[1], "--eval-stdin") == 0) {
        return run_eval_stdin();
    }
    test_feature_edge_cases();
    test_model_load_and_header_parity();
    printf("All C AI predictor and feature tests passed.\n");
    return 0;
}
