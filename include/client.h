#ifndef LINKIT_CLIENT_H
#define LINKIT_CLIENT_H

#include "common.h"
#include <pthread.h>
#include <stddef.h>

typedef struct {
    int id;
    int fd;
    int active;
    int registered;
    int closing;
    int refcount;
    int has_thread;
    pthread_t thread;
    char username[LINKIT_MAX_USERNAME_LEN];
    char addr_str[64];
    pthread_mutex_t send_lock;
    pthread_cond_t ref_zero_cond;
} ClientSlot;

typedef struct {
    ClientSlot *slots;
    int max_clients;
    int connected_count;
    int registered_count;
    pthread_mutex_t lock;
} ClientManager;

int client_manager_init(ClientManager *mgr, int max_clients);
void client_manager_destroy(ClientManager *mgr);

int client_add(ClientManager *mgr, int fd, const char *addr_str, int *out_id);
int client_set_thread(ClientManager *mgr, int client_id, pthread_t thread);
int client_register(ClientManager *mgr, int client_id, const char *username);
void client_remove(ClientManager *mgr, int client_id);
void client_disconnect_all(ClientManager *mgr);
void client_join_all_threads(ClientManager *mgr);

int client_get_username(ClientManager *mgr, int client_id, char *out, size_t out_size);
int client_send_line(ClientManager *mgr, int client_id, const char *line);
int client_send_private(ClientManager *mgr, const char *sender, const char *recipient,
                        const char *content);
int client_broadcast_chat(ClientManager *mgr, const char *sender, const char *content,
                          int exclude_client_id);
int client_format_users(ClientManager *mgr, char *out, size_t out_size);

#endif /* LINKIT_CLIENT_H */
