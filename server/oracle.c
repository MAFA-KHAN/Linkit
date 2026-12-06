#include "protocol.h"
#include "scheduler.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char *trim_ws(char *s) {
    while (*s != '\0' && isspace((unsigned char)*s)) {
        s++;
    }
    if (*s == '\0') {
        return s;
    }
    char *end = s + strlen(s) - 1;
    while (end > s && isspace((unsigned char)*end)) {
        *end-- = '\0';
    }
    return s;
}

int oracle_load_labels(OracleLabels *ol, const char *path, char *err_buf,
                       size_t err_buf_size) {
    if (ol == NULL || path == NULL) {
        if (err_buf && err_buf_size > 0) {
            snprintf(err_buf, err_buf_size, "Invalid label loader arguments");
        }
        return LINKIT_ERR_INVALID;
    }

    oracle_free_labels(ol);

    FILE *fp = fopen(path, "r");
    if (fp == NULL) {
        if (err_buf && err_buf_size > 0) {
            snprintf(err_buf, err_buf_size, "Cannot open label file '%s': %s",
                     path, strerror(errno));
        }
        return LINKIT_ERR_IO;
    }

    int cap = 64;
    ol->entries = calloc((size_t)cap, sizeof(LabelEntry));
    if (ol->entries == NULL) {
        fclose(fp);
        if (err_buf && err_buf_size > 0) {
            snprintf(err_buf, err_buf_size, "Out of memory loading labels");
        }
        return LINKIT_ERR_MEMORY;
    }
    ol->capacity = cap;
    ol->count = 0;

    char line[256];
    int line_no = 0;
    while (fgets(line, sizeof(line), fp) != NULL) {
        line_no++;
        char *trimmed = trim_ws(line);
        if (*trimmed == '\0' || *trimmed == '#') {
            continue;
        }

        char *comma = strchr(trimmed, ',');
        if (comma == NULL || strchr(comma + 1, ',') != NULL) {
            if (err_buf && err_buf_size > 0) {
                snprintf(err_buf, err_buf_size,
                         "Malformed label record on line %d of '%s'", line_no, path);
            }
            fclose(fp);
            oracle_free_labels(ol);
            return LINKIT_ERR_INVALID;
        }

        *comma = '\0';
        char *username = trim_ws(trimmed);
        char *label_str = trim_ws(comma + 1);

        if (!protocol_validate_username(username)) {
            if (err_buf && err_buf_size > 0) {
                snprintf(err_buf, err_buf_size,
                         "Invalid username '%s' on line %d of '%s'",
                         username, line_no, path);
            }
            fclose(fp);
            oracle_free_labels(ol);
            return LINKIT_ERR_INVALID;
        }

        ClientLabel label = LABEL_UNKNOWN;
        if (strcmp(label_str, "honest") == 0) {
            label = LABEL_HONEST;
        } else if (strcmp(label_str, "abusive") == 0) {
            label = LABEL_ABUSIVE;
        } else {
            if (err_buf && err_buf_size > 0) {
                snprintf(err_buf, err_buf_size,
                         "Invalid label '%s' on line %d (expected honest or abusive)",
                         label_str, line_no);
            }
            fclose(fp);
            oracle_free_labels(ol);
            return LINKIT_ERR_INVALID;
        }

        for (int i = 0; i < ol->count; i++) {
            if (strcmp(ol->entries[i].username, username) == 0) {
                if (err_buf && err_buf_size > 0) {
                    snprintf(err_buf, err_buf_size,
                             "Duplicate username '%s' on line %d of '%s'",
                             username, line_no, path);
                }
                fclose(fp);
                oracle_free_labels(ol);
                return LINKIT_ERR_DUPLICATE;
            }
        }

        if (ol->count >= ol->capacity) {
            int new_cap = ol->capacity * 2;
            LabelEntry *grown =
                realloc(ol->entries, (size_t)new_cap * sizeof(LabelEntry));
            if (grown == NULL) {
                fclose(fp);
                oracle_free_labels(ol);
                if (err_buf && err_buf_size > 0) {
                    snprintf(err_buf, err_buf_size, "Out of memory growing label table");
                }
                return LINKIT_ERR_MEMORY;
            }
            ol->entries = grown;
            ol->capacity = new_cap;
        }

        snprintf(ol->entries[ol->count].username,
                 sizeof(ol->entries[ol->count].username), "%s", username);
        ol->entries[ol->count].label = label;
        ol->count++;
    }

    fclose(fp);
    if (ol->count == 0) {
        if (err_buf && err_buf_size > 0) {
            snprintf(err_buf, err_buf_size, "Label file '%s' contains no records", path);
        }
        oracle_free_labels(ol);
        return LINKIT_ERR_INVALID;
    }

    ol->loaded = 1;
    return LINKIT_OK;
}

void oracle_free_labels(OracleLabels *ol) {
    if (ol == NULL) {
        return;
    }
    free(ol->entries);
    ol->entries = NULL;
    ol->count = 0;
    ol->capacity = 0;
    ol->loaded = 0;
}

ClientLabel oracle_lookup_label(const OracleLabels *ol, const char *username) {
    if (ol == NULL || !ol->loaded || username == NULL) {
        return LABEL_UNKNOWN;
    }
    for (int i = 0; i < ol->count; i++) {
        if (strcmp(ol->entries[i].username, username) == 0) {
            return ol->entries[i].label;
        }
    }
    return LABEL_UNKNOWN;
}

double oracle_label_to_weight(ClientLabel label) {
    if (label == LABEL_ABUSIVE) {
        return 0.20;
    }
    return 1.00;
}

double oracle_weight_for_client(void *ctx, int client_id, const char *username) {
    (void)client_id;
    const OracleLabels *ol = (const OracleLabels *)ctx;
    ClientLabel label = oracle_lookup_label(ol, username);
    return oracle_label_to_weight(label);
}
