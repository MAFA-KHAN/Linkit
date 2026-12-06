#include "client.h"
#include "protocol.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

int client_manager_init(ClientManager *mgr, int max_clients) {
    if (mgr == NULL || max_clients <= 0) {
        return LINKIT_ERR_INVALID;
    }
    memset(mgr, 0, sizeof(*mgr));
    mgr->slots = calloc((size_t)max_clients, sizeof(ClientSlot));
    if (mgr->slots == NULL) {
        return LINKIT_ERR_MEMORY;
    }
    mgr->max_clients = max_clients;
    if (pthread_mutex_init(&mgr->lock, NULL) != 0) {
        free(mgr->slots);
        mgr->slots = NULL;
        return LINKIT_ERR_MEMORY;
    }
    for (int i = 0; i < max_clients; i++) {
        mgr->slots[i].id = i;
        mgr->slots[i].fd = -1;
        pthread_mutex_init(&mgr->slots[i].send_lock, NULL);
        pthread_cond_init(&mgr->slots[i].ref_zero_cond, NULL);
    }
    return LINKIT_OK;
}

void client_manager_destroy(ClientManager *mgr) {
    if (mgr == NULL || mgr->slots == NULL) {
        return;
    }
    for (int i = 0; i < mgr->max_clients; i++) {
        if (mgr->slots[i].fd >= 0) {
            close(mgr->slots[i].fd);
            mgr->slots[i].fd = -1;
        }
        pthread_mutex_destroy(&mgr->slots[i].send_lock);
        pthread_cond_destroy(&mgr->slots[i].ref_zero_cond);
    }
    pthread_mutex_destroy(&mgr->lock);
    free(mgr->slots);
    mgr->slots = NULL;
    mgr->max_clients = 0;
}

int client_add(ClientManager *mgr, int fd, const char *addr_str, int *out_id) {
    if (mgr == NULL || fd < 0 || out_id == NULL) {
        return LINKIT_ERR_INVALID;
    }

    pthread_mutex_lock(&mgr->lock);
    int chosen = -1;
    for (int i = 0; i < mgr->max_clients; i++) {
        if (!mgr->slots[i].active && !mgr->slots[i].closing) {
            chosen = i;
            break;
        }
    }
    if (chosen < 0) {
        pthread_mutex_unlock(&mgr->lock);
        return LINKIT_ERR_FULL;
    }

    /* Join any finished reader thread on this slot before reusing it. */
    if (mgr->slots[chosen].has_thread) {
        pthread_t old_thread = mgr->slots[chosen].thread;
        mgr->slots[chosen].has_thread = 0;
        mgr->slots[chosen].closing = 1;
        pthread_mutex_unlock(&mgr->lock);

        pthread_join(old_thread, NULL);

        pthread_mutex_lock(&mgr->lock);
        mgr->slots[chosen].closing = 0;
    }

    ClientSlot *slot = &mgr->slots[chosen];
    slot->fd = fd;
    slot->active = 1;
    slot->registered = 0;
    slot->closing = 0;
    slot->refcount = 0;
    slot->username[0] = '\0';
    snprintf(slot->addr_str, sizeof(slot->addr_str), "%s",
             addr_str ? addr_str : "unknown");
    mgr->connected_count++;
    *out_id = chosen;
    pthread_mutex_unlock(&mgr->lock);
    return LINKIT_OK;
}

int client_set_thread(ClientManager *mgr, int client_id, pthread_t thread) {
    if (mgr == NULL || client_id < 0 || client_id >= mgr->max_clients) {
        return LINKIT_ERR_INVALID;
    }
    pthread_mutex_lock(&mgr->lock);
    mgr->slots[client_id].thread = thread;
    mgr->slots[client_id].has_thread = 1;
    pthread_mutex_unlock(&mgr->lock);
    return LINKIT_OK;
}

int client_register(ClientManager *mgr, int client_id, const char *username) {
    if (mgr == NULL || client_id < 0 || client_id >= mgr->max_clients ||
        !protocol_validate_username(username)) {
        return LINKIT_ERR_INVALID;
    }

    pthread_mutex_lock(&mgr->lock);
    ClientSlot *slot = &mgr->slots[client_id];
    if (!slot->active || slot->closing) {
        pthread_mutex_unlock(&mgr->lock);
        return LINKIT_ERR_NOT_FOUND;
    }
    if (slot->registered) {
        pthread_mutex_unlock(&mgr->lock);
        return LINKIT_ERR_INVALID;
    }
    for (int i = 0; i < mgr->max_clients; i++) {
        if (mgr->slots[i].active && mgr->slots[i].registered &&
            strcmp(mgr->slots[i].username, username) == 0) {
            pthread_mutex_unlock(&mgr->lock);
            return LINKIT_ERR_DUPLICATE;
        }
    }

    snprintf(slot->username, sizeof(slot->username), "%s", username);
    slot->registered = 1;
    mgr->registered_count++;
    pthread_mutex_unlock(&mgr->lock);
    return LINKIT_OK;
}

void client_remove(ClientManager *mgr, int client_id) {
    if (mgr == NULL || client_id < 0 || client_id >= mgr->max_clients) {
        return;
    }

    pthread_mutex_lock(&mgr->lock);
    ClientSlot *slot = &mgr->slots[client_id];
    if (!slot->active || slot->closing) {
        pthread_mutex_unlock(&mgr->lock);
        return;
    }

    slot->closing = 1;
    if (slot->fd >= 0) {
        shutdown(slot->fd, SHUT_RDWR);
    }
    while (slot->refcount > 0) {
        pthread_cond_wait(&slot->ref_zero_cond, &mgr->lock);
    }
    if (slot->fd >= 0) {
        close(slot->fd);
        slot->fd = -1;
    }
    if (slot->registered) {
        mgr->registered_count--;
    }
    if (mgr->connected_count > 0) {
        mgr->connected_count--;
    }
    slot->registered = 0;
    slot->active = 0;
    slot->closing = 0;
    slot->username[0] = '\0';
    pthread_mutex_unlock(&mgr->lock);
}

void client_disconnect_all(ClientManager *mgr) {
    if (mgr == NULL) {
        return;
    }
    pthread_mutex_lock(&mgr->lock);
    for (int i = 0; i < mgr->max_clients; i++) {
        if (mgr->slots[i].active && mgr->slots[i].fd >= 0) {
            shutdown(mgr->slots[i].fd, SHUT_RDWR);
        }
    }
    pthread_mutex_unlock(&mgr->lock);
}

void client_join_all_threads(ClientManager *mgr) {
    if (mgr == NULL) {
        return;
    }
    pthread_mutex_lock(&mgr->lock);
    for (int i = 0; i < mgr->max_clients; i++) {
        if (mgr->slots[i].has_thread) {
            pthread_t t = mgr->slots[i].thread;
            mgr->slots[i].has_thread = 0;
            pthread_mutex_unlock(&mgr->lock);
            pthread_join(t, NULL);
            pthread_mutex_lock(&mgr->lock);
        }
    }
    pthread_mutex_unlock(&mgr->lock);
}

int client_get_username(ClientManager *mgr, int client_id, char *out, size_t out_size) {
    if (mgr == NULL || client_id < 0 || client_id >= mgr->max_clients ||
        out == NULL || out_size == 0) {
        return LINKIT_ERR_INVALID;
    }
    pthread_mutex_lock(&mgr->lock);
    ClientSlot *slot = &mgr->slots[client_id];
    if (!slot->active || !slot->registered) {
        pthread_mutex_unlock(&mgr->lock);
        return LINKIT_ERR_NOT_FOUND;
    }
    snprintf(out, out_size, "%s", slot->username);
    pthread_mutex_unlock(&mgr->lock);
    return LINKIT_OK;
}

static int send_to_slot_id(ClientManager *mgr, int client_id, const char *line,
                           int require_registered) {
    if (mgr == NULL || client_id < 0 || client_id >= mgr->max_clients || line == NULL) {
        return LINKIT_ERR_INVALID;
    }

    pthread_mutex_lock(&mgr->lock);
    ClientSlot *slot = &mgr->slots[client_id];
    if (!slot->active || slot->closing || slot->fd < 0 ||
        (require_registered && !slot->registered)) {
        pthread_mutex_unlock(&mgr->lock);
        return LINKIT_ERR_NOT_FOUND;
    }
    int fd = slot->fd;
    slot->refcount++;
    pthread_mutex_unlock(&mgr->lock);

    pthread_mutex_lock(&slot->send_lock);
    int rc = protocol_send_line(fd, line);
    pthread_mutex_unlock(&slot->send_lock);

    pthread_mutex_lock(&mgr->lock);
    slot->refcount--;
    if (slot->closing && slot->refcount == 0) {
        pthread_cond_broadcast(&slot->ref_zero_cond);
    }
    pthread_mutex_unlock(&mgr->lock);
    return rc;
}

int client_send_line(ClientManager *mgr, int client_id, const char *line) {
    return send_to_slot_id(mgr, client_id, line, 0);
}

int client_send_private(ClientManager *mgr, const char *sender, const char *recipient,
                        const char *content) {
    if (mgr == NULL || sender == NULL || recipient == NULL || content == NULL) {
        return LINKIT_ERR_INVALID;
    }

    int target_id = -1;
    pthread_mutex_lock(&mgr->lock);
    for (int i = 0; i < mgr->max_clients; i++) {
        if (mgr->slots[i].active && mgr->slots[i].registered && !mgr->slots[i].closing &&
            strcmp(mgr->slots[i].username, recipient) == 0) {
            target_id = i;
            break;
        }
    }
    pthread_mutex_unlock(&mgr->lock);

    if (target_id < 0) {
        return LINKIT_ERR_NOT_FOUND;
    }

    char line[LINKIT_MAX_LINE_LEN];
    snprintf(line, sizeof(line), "PM %s %s", sender, content);
    return send_to_slot_id(mgr, target_id, line, 1);
}

int client_broadcast_chat(ClientManager *mgr, const char *sender, const char *content,
                          int exclude_client_id) {
    if (mgr == NULL || sender == NULL || content == NULL) {
        return LINKIT_ERR_INVALID;
    }

    int *targets = malloc((size_t)mgr->max_clients * sizeof(int));
    if (targets == NULL) {
        return LINKIT_ERR_MEMORY;
    }
    int target_count = 0;

    pthread_mutex_lock(&mgr->lock);
    for (int i = 0; i < mgr->max_clients; i++) {
        if (mgr->slots[i].active && mgr->slots[i].registered && !mgr->slots[i].closing) {
            if (i == exclude_client_id && strcmp(mgr->slots[i].username, sender) == 0) {
                continue;
            }
            targets[target_count++] = i;
        }
    }
    pthread_mutex_unlock(&mgr->lock);

    char line[LINKIT_MAX_LINE_LEN];
    snprintf(line, sizeof(line), "CHAT %s %s", sender, content);

    int delivered = 0;
    for (int i = 0; i < target_count; i++) {
        if (send_to_slot_id(mgr, targets[i], line, 1) == LINKIT_OK) {
            delivered++;
        }
    }

    free(targets);
    return delivered;
}

int client_format_users(ClientManager *mgr, char *out, size_t out_size) {
    if (mgr == NULL || out == NULL || out_size < 16) {
        return LINKIT_ERR_INVALID;
    }

    snprintf(out, out_size, "USERS ");
    size_t used = strlen(out);
    int first = 1;

    pthread_mutex_lock(&mgr->lock);
    for (int i = 0; i < mgr->max_clients; i++) {
        if (mgr->slots[i].active && mgr->slots[i].registered && !mgr->slots[i].closing) {
            size_t ulen = strlen(mgr->slots[i].username);
            size_t needed = ulen + (first ? 0 : 1);
            if (used + needed + 1 >= out_size) {
                break;
            }
            if (!first) {
                out[used++] = ',';
            }
            memcpy(out + used, mgr->slots[i].username, ulen);
            used += ulen;
            out[used] = '\0';
            first = 0;
        }
    }
    pthread_mutex_unlock(&mgr->lock);
    return LINKIT_OK;
}
