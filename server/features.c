#include "features.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    double ts;
    int orig_idx;
    const char *content;
} WindowItem;

static int cmp_window_item(const void *a, const void *b) {
    const WindowItem *wa = (const WindowItem *)a;
    const WindowItem *wb = (const WindowItem *)b;
    if (wa->ts < wb->ts) return -1;
    if (wa->ts > wb->ts) return 1;
    if (wa->orig_idx < wb->orig_idx) return -1;
    if (wa->orig_idx > wb->orig_idx) return 1;
    return 0;
}

static int is_ascii_ws(unsigned char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f';
}

static char *dup_trimmed(const char *s) {
    if (s == NULL) {
        char *empty = malloc(1);
        if (empty) empty[0] = '\0';
        return empty;
    }
    size_t len = strlen(s);
    size_t start = 0;
    while (start < len && is_ascii_ws((unsigned char)s[start])) {
        start++;
    }
    size_t end = len;
    while (end > start && is_ascii_ws((unsigned char)s[end - 1])) {
        end--;
    }
    size_t out_len = end - start;
    char *out = malloc(out_len + 1);
    if (out == NULL) {
        return NULL;
    }
    if (out_len > 0) {
        memcpy(out, s + start, out_len);
    }
    out[out_len] = '\0';
    return out;
}

static char *dup_string(const char *s) {
    const char *src = s ? s : "";
    size_t len = strlen(src);
    char *copy = malloc(len + 1);
    if (copy == NULL) {
        return NULL;
    }
    memcpy(copy, src, len + 1);
    return copy;
}

double features_timespec_to_sec(struct timespec ts) {
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

int features_history_init(ClientFeatureHistory *hist) {
    if (hist == NULL) {
        return LINKIT_ERR_INVALID;
    }
    memset(hist, 0, sizeof(*hist));
    hist->capacity = 64;
    hist->entries = calloc((size_t)hist->capacity, sizeof(FeatureHistoryEntry));
    if (hist->entries == NULL) {
        return LINKIT_ERR_MEMORY;
    }
    if (pthread_mutex_init(&hist->lock, NULL) != 0) {
        free(hist->entries);
        hist->entries = NULL;
        return LINKIT_ERR_MEMORY;
    }
    return LINKIT_OK;
}

void features_history_destroy(ClientFeatureHistory *hist) {
    if (hist == NULL) {
        return;
    }
    if (hist->entries != NULL) {
        for (int i = 0; i < hist->count; i++) {
            free(hist->entries[i].content);
        }
        free(hist->entries);
        hist->entries = NULL;
    }
    hist->count = 0;
    hist->capacity = 0;
    pthread_mutex_destroy(&hist->lock);
}

void features_history_clear(ClientFeatureHistory *hist) {
    if (hist == NULL) {
        return;
    }
    pthread_mutex_lock(&hist->lock);
    for (int i = 0; i < hist->count; i++) {
        free(hist->entries[i].content);
        hist->entries[i].content = NULL;
    }
    hist->count = 0;
    pthread_mutex_unlock(&hist->lock);
}

int features_history_add_and_extract(ClientFeatureHistory *hist, double timestamp_sec,
                                     const char *content,
                                     double out_features[LINKIT_NUM_FEATURES]) {
    if (hist == NULL || out_features == NULL) {
        return LINKIT_ERR_INVALID;
    }

    pthread_mutex_lock(&hist->lock);

    /* Prune entries strictly outside the 5-second window relative to timestamp_sec */
    double cutoff = timestamp_sec - LINKIT_WINDOW_5S;
    int keep = 0;
    for (int i = 0; i < hist->count; i++) {
        if (hist->entries[i].timestamp_sec > cutoff) {
            if (keep != i) {
                hist->entries[keep] = hist->entries[i];
            }
            keep++;
        } else {
            free(hist->entries[i].content);
            hist->entries[i].content = NULL;
        }
    }
    hist->count = keep;

    if (hist->count >= hist->capacity) {
        int new_cap = hist->capacity * 2;
        FeatureHistoryEntry *grown =
            realloc(hist->entries, (size_t)new_cap * sizeof(FeatureHistoryEntry));
        if (grown == NULL) {
            pthread_mutex_unlock(&hist->lock);
            return LINKIT_ERR_MEMORY;
        }
        hist->entries = grown;
        hist->capacity = new_cap;
    }

    char *copy = dup_string(content);
    if (copy == NULL) {
        pthread_mutex_unlock(&hist->lock);
        return LINKIT_ERR_MEMORY;
    }
    hist->entries[hist->count].timestamp_sec = timestamp_sec;
    hist->entries[hist->count].content = copy;
    hist->count++;

    features_extract(hist->entries, hist->count, timestamp_sec, out_features);

    pthread_mutex_unlock(&hist->lock);
    return LINKIT_OK;
}

void features_extract(const FeatureHistoryEntry *entries, int count, double ref_time,
                      double out_features[LINKIT_NUM_FEATURES]) {
    for (int i = 0; i < LINKIT_NUM_FEATURES; i++) {
        out_features[i] = 0.0;
    }
    if (entries == NULL || count <= 0) {
        return;
    }

    double t1_low = ref_time - LINKIT_WINDOW_1S;
    double t5_low = ref_time - LINKIT_WINDOW_5S;

    WindowItem *w5 = malloc((size_t)count * sizeof(WindowItem));
    if (w5 == NULL) {
        return;
    }

    int n5 = 0;
    for (int i = 0; i < count; i++) {
        double ts = entries[i].timestamp_sec;
        if (ts > t5_low && ts <= ref_time) {
            w5[n5].ts = ts;
            w5[n5].orig_idx = i;
            w5[n5].content = entries[i].content ? entries[i].content : "";
            n5++;
        }
    }

    if (n5 == 0) {
        free(w5);
        return;
    }

    qsort(w5, (size_t)n5, sizeof(WindowItem), cmp_window_item);

    int n1 = 0;
    for (int i = 0; i < n5; i++) {
        if (w5[i].ts > t1_low) {
            n1++;
        }
    }

    double mean_inter = 0.0;
    double var_inter = 0.0;
    if (n5 >= 2) {
        int gap_count = n5 - 1;
        double sum_gaps = 0.0;
        for (int i = 0; i < gap_count; i++) {
            sum_gaps += (w5[i + 1].ts - w5[i].ts);
        }
        mean_inter = sum_gaps / (double)gap_count;

        double sum_sq = 0.0;
        for (int i = 0; i < gap_count; i++) {
            double diff = (w5[i + 1].ts - w5[i].ts) - mean_inter;
            sum_sq += diff * diff;
        }
        var_inter = sum_sq / (double)gap_count;
    }

    char **norm_seen = calloc((size_t)n5, sizeof(char *));
    int dup_count = 0;
    size_t total_bytes = 0;

    if (norm_seen != NULL) {
        for (int i = 0; i < n5; i++) {
            total_bytes += strlen(w5[i].content);
            char *norm = dup_trimmed(w5[i].content);
            if (norm == NULL) {
                continue;
            }
            int found = 0;
            for (int j = 0; j < i; j++) {
                if (norm_seen[j] != NULL && strcmp(norm_seen[j], norm) == 0) {
                    found = 1;
                    break;
                }
            }
            if (found) {
                dup_count++;
            }
            norm_seen[i] = norm;
        }
        for (int i = 0; i < n5; i++) {
            free(norm_seen[i]);
        }
        free(norm_seen);
    }

    out_features[0] = (double)n1;
    out_features[1] = (double)n5;
    out_features[2] = mean_inter;
    out_features[3] = var_inter;
    out_features[4] = (double)dup_count / (double)n5;
    out_features[5] = (double)total_bytes / (double)n5;

    free(w5);
}
