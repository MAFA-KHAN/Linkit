#include "ai_predictor.h"
#include "scheduler.h"

#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *EXPECTED_FEATURES[LINKIT_NUM_FEATURES] = {
    "messages_1s",
    "messages_5s",
    "mean_interarrival",
    "variance_interarrival",
    "duplicate_ratio",
    "mean_message_length",
};

void ai_predictor_init(AIPredictor *pred) {
    if (pred == NULL) {
        return;
    }
    memset(pred, 0, sizeof(*pred));
}

static int parse_json_double_array(const char *json, const char *key, double *out,
                                   int expected_len) {
    char pattern[128];
    snprintf(pattern, sizeof(pattern), "\"%s\"", key);
    const char *p = strstr(json, pattern);
    if (p == NULL) {
        return 0;
    }
    p = strchr(p, '[');
    if (p == NULL) {
        return 0;
    }
    p++;

    for (int i = 0; i < expected_len; i++) {
        while (*p != '\0' && (isspace((unsigned char)*p) || *p == ',')) {
            p++;
        }
        if (*p == '\0' || *p == ']') {
            return 0;
        }
        char *end = NULL;
        errno = 0;
        double val = strtod(p, &end);
        if (errno != 0 || end == p || !isfinite(val)) {
            return 0;
        }
        out[i] = val;
        p = end;
    }

    while (*p != '\0' && isspace((unsigned char)*p)) {
        p++;
    }
    return (*p == ']');
}

static int parse_json_scalar_double(const char *json, const char *key, double *out) {
    char pattern[128];
    snprintf(pattern, sizeof(pattern), "\"%s\"", key);
    const char *p = strstr(json, pattern);
    if (p == NULL) {
        return 0;
    }
    p = strchr(p, ':');
    if (p == NULL) {
        return 0;
    }
    p++;
    while (*p != '\0' && isspace((unsigned char)*p)) {
        p++;
    }
    char *end = NULL;
    errno = 0;
    double val = strtod(p, &end);
    if (errno != 0 || end == p || !isfinite(val)) {
        return 0;
    }
    *out = val;
    return 1;
}

static int verify_feature_order(const char *json) {
    const char *p = strstr(json, "\"feature_names\"");
    if (p == NULL) {
        return 0;
    }
    p = strchr(p, '[');
    if (p == NULL) {
        return 0;
    }
    const char *end_arr = strchr(p, ']');
    if (end_arr == NULL) {
        return 0;
    }

    const char *cursor = p;
    for (int i = 0; i < LINKIT_NUM_FEATURES; i++) {
        char quoted[64];
        snprintf(quoted, sizeof(quoted), "\"%s\"", EXPECTED_FEATURES[i]);
        const char *found = strstr(cursor, quoted);
        if (found == NULL || found > end_arr) {
            return 0;
        }
        cursor = found + strlen(quoted);
    }
    return 1;
}

int ai_predictor_load(AIPredictor *pred, const char *metadata_path, char *err_buf,
                      size_t err_buf_size) {
    if (pred == NULL || metadata_path == NULL) {
        if (err_buf && err_buf_size > 0) {
            snprintf(err_buf, err_buf_size, "Invalid model loader arguments");
        }
        return LINKIT_ERR_INVALID;
    }

    ai_predictor_init(pred);

    FILE *fp = fopen(metadata_path, "rb");
    if (fp == NULL) {
        if (err_buf && err_buf_size > 0) {
            snprintf(err_buf, err_buf_size, "Cannot open model file '%s': %s",
                     metadata_path, strerror(errno));
        }
        return LINKIT_ERR_IO;
    }

    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        return LINKIT_ERR_IO;
    }
    long fsize = ftell(fp);
    if (fsize <= 0 || fsize > 1048576L) {
        fclose(fp);
        if (err_buf && err_buf_size > 0) {
            snprintf(err_buf, err_buf_size, "Invalid model file size in '%s'",
                     metadata_path);
        }
        return LINKIT_ERR_INVALID;
    }
    rewind(fp);

    char *buf = malloc((size_t)fsize + 1);
    if (buf == NULL) {
        fclose(fp);
        return LINKIT_ERR_MEMORY;
    }
    size_t nread = fread(buf, 1, (size_t)fsize, fp);
    fclose(fp);
    buf[nread] = '\0';

    double num_feat_d = 0.0;
    if (!parse_json_scalar_double(buf, "num_features", &num_feat_d) ||
        (int)num_feat_d != LINKIT_NUM_FEATURES || !verify_feature_order(buf)) {
        free(buf);
        if (err_buf && err_buf_size > 0) {
            snprintf(err_buf, err_buf_size,
                     "Model feature specification mismatch in '%s'", metadata_path);
        }
        return LINKIT_ERR_INVALID;
    }

    if (!parse_json_double_array(buf, "scaler_mean", pred->scaler_mean,
                                 LINKIT_NUM_FEATURES) ||
        !parse_json_double_array(buf, "scaler_scale", pred->scaler_scale,
                                 LINKIT_NUM_FEATURES) ||
        !parse_json_double_array(buf, "coefficients", pred->coefficients,
                                 LINKIT_NUM_FEATURES) ||
        !parse_json_scalar_double(buf, "intercept", &pred->intercept)) {
        free(buf);
        ai_predictor_init(pred);
        if (err_buf && err_buf_size > 0) {
            snprintf(err_buf, err_buf_size,
                     "Failed to parse model parameters in '%s'", metadata_path);
        }
        return LINKIT_ERR_INVALID;
    }

    free(buf);

    for (int i = 0; i < LINKIT_NUM_FEATURES; i++) {
        if (pred->scaler_scale[i] <= 0.0) {
            ai_predictor_init(pred);
            if (err_buf && err_buf_size > 0) {
                snprintf(err_buf, err_buf_size, "Invalid non-positive scaler scale");
            }
            return LINKIT_ERR_INVALID;
        }
    }

    pred->num_features = LINKIT_NUM_FEATURES;
    pred->loaded = 1;

    double p0 = 0.0;
    double w0 = 1.0;
    ai_predictor_cold_start(pred, &p0, &w0);
    pred->cold_start_prob = p0;
    pred->cold_start_weight = w0;

    return LINKIT_OK;
}

int ai_predictor_transform_and_predict(const AIPredictor *pred,
                                       const double raw_features[LINKIT_NUM_FEATURES],
                                       double out_scaled[LINKIT_NUM_FEATURES],
                                       double *out_prob) {
    if (pred == NULL || !pred->loaded || raw_features == NULL || out_prob == NULL) {
        return LINKIT_ERR_INVALID;
    }

    double z = pred->intercept;
    for (int i = 0; i < LINKIT_NUM_FEATURES; i++) {
        double scaled = (raw_features[i] - pred->scaler_mean[i]) / pred->scaler_scale[i];
        if (out_scaled != NULL) {
            out_scaled[i] = scaled;
        }
        z += pred->coefficients[i] * scaled;
    }

    double prob;
    if (z >= 0.0) {
        prob = 1.0 / (1.0 + exp(-z));
    } else {
        double ez = exp(z);
        prob = ez / (1.0 + ez);
    }

    *out_prob = prob;
    return LINKIT_OK;
}

double ai_predictor_predict(const AIPredictor *pred,
                            const double raw_features[LINKIT_NUM_FEATURES]) {
    double prob = 0.0;
    if (ai_predictor_transform_and_predict(pred, raw_features, NULL, &prob) !=
        LINKIT_OK) {
        return 0.0;
    }
    return prob;
}

int ai_predictor_cold_start(const AIPredictor *pred, double *out_prob,
                            double *out_weight) {
    if (pred == NULL || !pred->loaded) {
        return LINKIT_ERR_INVALID;
    }
    double zeros[LINKIT_NUM_FEATURES] = {0.0, 0.0, 0.0, 0.0, 0.0, 0.0};
    double p0 = ai_predictor_predict(pred, zeros);
    double w0 = ai_fair_prob_to_weight(p0);
    if (out_prob != NULL) {
        *out_prob = p0;
    }
    if (out_weight != NULL) {
        *out_weight = w0;
    }
    return LINKIT_OK;
}
