#include "scheduler.h"

#include <limits.h>

int fcfs_select_client(const QueueSystem *qs) {
    if (qs == NULL) {
        return -1;
    }
    int best_client = -1;
    unsigned long long best_seq = ULLONG_MAX;

    for (int i = 0; i < qs->max_clients; i++) {
        const ClientQueue *cq = &qs->client_queues[i];
        if (cq->count > 0) {
            const QueuedItem *head_item = &cq->items[cq->head];
            if (head_item->enqueue_seq < best_seq) {
                best_seq = head_item->enqueue_seq;
                best_client = i;
            }
        }
    }
    return best_client;
}
