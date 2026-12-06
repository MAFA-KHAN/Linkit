#ifndef LINKIT_COMMON_H
#define LINKIT_COMMON_H

#include <stddef.h>
#include <time.h>

#define LINKIT_MAX_USERNAME_LEN 64
#define LINKIT_MAX_MESSAGE_LEN 1024
#define LINKIT_MAX_MESSAGE_BUF (LINKIT_MAX_MESSAGE_LEN + 1)
#define LINKIT_MAX_LINE_LEN 2048
#define LINKIT_MAX_OUT_LINE_LEN 4096
#define LINKIT_MAX_POLICY_LEN 32
#define LINKIT_DEFAULT_CONFIG_PATH "config/server.conf"

typedef enum {
    LINKIT_OK = 0,
    LINKIT_ERR_INVALID = -1,
    LINKIT_ERR_FULL = -2,
    LINKIT_ERR_NOT_FOUND = -3,
    LINKIT_ERR_DUPLICATE = -4,
    LINKIT_ERR_IO = -5,
    LINKIT_ERR_MEMORY = -6
} LinkitStatus;

typedef struct {
    int server_port;
    int max_clients;
    int worker_threads;
    int per_client_queue_capacity;
    int global_queue_capacity;
    int monitor_interval_ms;
    int max_message_length;
    unsigned int service_cost_us;
    char default_policy[LINKIT_MAX_POLICY_LEN];
    int token_bucket_capacity;
    int token_refill_rate;
} ServerConfig;

typedef struct {
    unsigned long long message_id;
    int sender_id;
    char sender[LINKIT_MAX_USERNAME_LEN];
    char recipient[LINKIT_MAX_USERNAME_LEN];
    char content[LINKIT_MAX_MESSAGE_BUF];

    struct timespec arrival_time;
    struct timespec service_start_time;
    struct timespec completion_time;

    int is_public;
} Message;

void config_init_defaults(ServerConfig *cfg);
int config_load_file(const char *path, ServerConfig *cfg);
int config_validate(const ServerConfig *cfg, char *err_buf, size_t err_buf_size);
void config_print(const ServerConfig *cfg);

#endif /* LINKIT_COMMON_H */
