#include "scheduler.h"

int rr_select_client(const QueueSystem *qs, int *cursor) {
    if (qs == NULL || cursor == NULL || qs->max_clients <= 0) {
        return -1;
    }
    int start = (*cursor + 1) % qs->max_clients;
    for (int offset = 0; offset < qs->max_clients; offset++) {
        int idx = (start + offset) % qs->max_clients;
        if (qs->client_queues[idx].count > 0) {
            *cursor = idx;
            return idx;
        }
    }
    return -1;
}
