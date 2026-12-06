#ifndef LINKIT_AI_PREDICTOR_H
#define LINKIT_AI_PREDICTOR_H

#include "common.h"
#include "features.h"
#include <stddef.h>

typedef struct {
    int loaded;
    int num_features;
    double scaler_mean[LINKIT_NUM_FEATURES];
    double scaler_scale[LINKIT_NUM_FEATURES];
    double coefficients[LINKIT_NUM_FEATURES];
    double intercept;
    double cold_start_prob;
    double cold_start_weight;
} AIPredictor;

void ai_predictor_init(AIPredictor *pred);
int ai_predictor_load(AIPredictor *pred, const char *metadata_path, char *err_buf,
                      size_t err_buf_size);
int ai_predictor_transform_and_predict(const AIPredictor *pred,
                                       const double raw_features[LINKIT_NUM_FEATURES],
                                       double out_scaled[LINKIT_NUM_FEATURES],
                                       double *out_prob);
double ai_predictor_predict(const AIPredictor *pred,
                            const double raw_features[LINKIT_NUM_FEATURES]);
int ai_predictor_cold_start(const AIPredictor *pred, double *out_prob,
                            double *out_weight);

#endif /* LINKIT_AI_PREDICTOR_H */
