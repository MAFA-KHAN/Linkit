#ifndef LINKIT_FEATURES_H
#define LINKIT_FEATURES_H

#include "common.h"
#include <pthread.h>
#include <stddef.h>

#define LINKIT_NUM_FEATURES 6
#define LINKIT_WINDOW_1S 1.0
#define LINKIT_WINDOW_5S 5.0

typedef struct {
    double timestamp_sec;
    char *content;
} FeatureHistoryEntry;

typedef struct {
    FeatureHistoryEntry *entries;
    int count;
    int capacity;
    pthread_mutex_t lock;
} ClientFeatureHistory;

int features_history_init(ClientFeatureHistory *hist);
void features_history_destroy(ClientFeatureHistory *hist);
void features_history_clear(ClientFeatureHistory *hist);
int features_history_add_and_extract(ClientFeatureHistory *hist, double timestamp_sec,
                                     const char *content,
                                     double out_features[LINKIT_NUM_FEATURES]);

void features_extract(const FeatureHistoryEntry *entries, int count, double ref_time,
                      double out_features[LINKIT_NUM_FEATURES]);

double features_timespec_to_sec(struct timespec ts);

#endif /* LINKIT_FEATURES_H */
