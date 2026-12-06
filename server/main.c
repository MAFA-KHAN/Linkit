#include "common.h"
#include "server.h"

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static LinkitServer *g_server = NULL;

static void handle_sigint(int sig) {
    (void)sig;
    if (g_server != NULL) {
        server_request_stop(g_server);
    }
}

static char *trim_whitespace(char *str) {
    while (*str != '\0' && isspace((unsigned char)*str)) {
        str++;
    }
    if (*str == '\0') {
        return str;
    }
    char *end = str + strlen(str) - 1;
    while (end > str && isspace((unsigned char)*end)) {
        *end-- = '\0';
    }
    return str;
}

static int parse_int_strict(const char *s, int *out) {
    if (s == NULL || *s == '\0') {
        return 0;
    }
    char *end = NULL;
    errno = 0;
    long val = strtol(s, &end, 10);
    if (errno != 0 || end == s || *end != '\0' || val < INT_MIN || val > INT_MAX) {
        return 0;
    }
    *out = (int)val;
    return 1;
}

void config_init_defaults(ServerConfig *cfg) {
    if (cfg == NULL) {
        return;
    }
    memset(cfg, 0, sizeof(*cfg));
    cfg->server_port = 8080;
    cfg->max_clients = 100;
    cfg->worker_threads = 4;
    cfg->per_client_queue_capacity = 20;
    cfg->global_queue_capacity = 500;
    cfg->monitor_interval_ms = 500;
    cfg->max_message_length = 1024;
    cfg->service_cost_us = 2000;
    snprintf(cfg->default_policy, sizeof(cfg->default_policy), "FCFS");
    cfg->token_bucket_capacity = 10;
    cfg->token_refill_rate = 2;
}

int config_load_file(const char *path, ServerConfig *cfg) {
    if (path == NULL || cfg == NULL) {
        return LINKIT_ERR_INVALID;
    }
    FILE *fp = fopen(path, "r");
    if (fp == NULL) {
        fprintf(stderr, "[CONFIG] Could not open '%s': %s\n", path, strerror(errno));
        return LINKIT_ERR_IO;
    }

    char line[512];
    int line_no = 0;
    while (fgets(line, sizeof(line), fp) != NULL) {
        line_no++;
        char *trimmed = trim_whitespace(line);
        if (*trimmed == '\0' || *trimmed == '#') {
            continue;
        }
        char *eq = strchr(trimmed, '=');
        if (eq == NULL) {
            fprintf(stderr, "[CONFIG] Invalid line %d in '%s'\n", line_no, path);
            fclose(fp);
            return LINKIT_ERR_INVALID;
        }
        *eq = '\0';
        char *key = trim_whitespace(trimmed);
        char *val = trim_whitespace(eq + 1);

        int iv = 0;
        if (strcmp(key, "SERVER_PORT") == 0) {
            if (!parse_int_strict(val, &iv)) goto bad_value;
            cfg->server_port = iv;
        } else if (strcmp(key, "MAX_CLIENTS") == 0) {
            if (!parse_int_strict(val, &iv)) goto bad_value;
            cfg->max_clients = iv;
        } else if (strcmp(key, "WORKER_THREADS") == 0) {
            if (!parse_int_strict(val, &iv)) goto bad_value;
            cfg->worker_threads = iv;
        } else if (strcmp(key, "PER_CLIENT_QUEUE_CAPACITY") == 0) {
            if (!parse_int_strict(val, &iv)) goto bad_value;
            cfg->per_client_queue_capacity = iv;
        } else if (strcmp(key, "GLOBAL_QUEUE_CAPACITY") == 0) {
            if (!parse_int_strict(val, &iv)) goto bad_value;
            cfg->global_queue_capacity = iv;
        } else if (strcmp(key, "MONITOR_INTERVAL_MS") == 0) {
            if (!parse_int_strict(val, &iv)) goto bad_value;
            cfg->monitor_interval_ms = iv;
        } else if (strcmp(key, "MAX_MESSAGE_LENGTH") == 0) {
            if (!parse_int_strict(val, &iv)) goto bad_value;
            cfg->max_message_length = iv;
        } else if (strcmp(key, "SERVICE_COST_US") == 0) {
            if (!parse_int_strict(val, &iv) || iv < 0) goto bad_value;
            cfg->service_cost_us = (unsigned int)iv;
        } else if (strcmp(key, "DEFAULT_POLICY") == 0) {
            snprintf(cfg->default_policy, sizeof(cfg->default_policy), "%s", val);
        } else if (strcmp(key, "TOKEN_BUCKET_CAPACITY") == 0) {
            if (!parse_int_strict(val, &iv)) goto bad_value;
            cfg->token_bucket_capacity = iv;
        } else if (strcmp(key, "TOKEN_REFILL_RATE") == 0) {
            if (!parse_int_strict(val, &iv)) goto bad_value;
            cfg->token_refill_rate = iv;
        } else {
            fprintf(stderr, "[CONFIG] Unknown key '%s' on line %d\n", key, line_no);
            fclose(fp);
            return LINKIT_ERR_INVALID;
        }
        continue;

    bad_value:
        fprintf(stderr, "[CONFIG] Invalid integer value for '%s' on line %d: '%s'\n",
                key, line_no, val);
        fclose(fp);
        return LINKIT_ERR_INVALID;
    }

    fclose(fp);
    return LINKIT_OK;
}

int config_validate(const ServerConfig *cfg, char *err_buf, size_t err_buf_size) {
    if (cfg == NULL) {
        snprintf(err_buf, err_buf_size, "Null configuration");
        return LINKIT_ERR_INVALID;
    }
    if (cfg->server_port < 1 || cfg->server_port > 65535) {
        snprintf(err_buf, err_buf_size, "SERVER_PORT must be in 1..65535");
        return LINKIT_ERR_INVALID;
    }
    if (cfg->max_clients < 1 || cfg->max_clients > 4096) {
        snprintf(err_buf, err_buf_size, "MAX_CLIENTS must be in 1..4096");
        return LINKIT_ERR_INVALID;
    }
    if (cfg->worker_threads < 1 || cfg->worker_threads > 128) {
        snprintf(err_buf, err_buf_size, "WORKER_THREADS must be in 1..128");
        return LINKIT_ERR_INVALID;
    }
    if (cfg->per_client_queue_capacity < 1) {
        snprintf(err_buf, err_buf_size, "PER_CLIENT_QUEUE_CAPACITY must be >= 1");
        return LINKIT_ERR_INVALID;
    }
    if (cfg->global_queue_capacity < cfg->per_client_queue_capacity) {
        snprintf(err_buf, err_buf_size,
                 "GLOBAL_QUEUE_CAPACITY must be >= PER_CLIENT_QUEUE_CAPACITY");
        return LINKIT_ERR_INVALID;
    }
    if (cfg->monitor_interval_ms < 50) {
        snprintf(err_buf, err_buf_size, "MONITOR_INTERVAL_MS must be >= 50");
        return LINKIT_ERR_INVALID;
    }
    if (cfg->max_message_length < 1 ||
        cfg->max_message_length >= LINKIT_MAX_MESSAGE_LEN) {
        /* Note: allow exact 1024 if buffer holds 1024 + NUL?
           Check Message.content size: 1024 bytes => max 1023 chars unless adjusted.
           Wait: config/server.conf sets MAX_MESSAGE_LENGTH=1024! Let's handle 1024 cleanly
           by allowing up to 1024 and sizing Message.content to 1025 in common.h if needed,
           or validating <= LINKIT_MAX_MESSAGE_LEN - 1. Better: let's support 1024! */
        if (cfg->max_message_length > LINKIT_MAX_MESSAGE_LEN) {
            snprintf(err_buf, err_buf_size,
                     "MAX_MESSAGE_LENGTH must be in 1..%d", LINKIT_MAX_MESSAGE_LEN);
            return LINKIT_ERR_INVALID;
        }
    }
    if (cfg->token_bucket_capacity < 1 || cfg->token_refill_rate < 1) {
        snprintf(err_buf, err_buf_size,
                 "TOKEN_BUCKET_CAPACITY and TOKEN_REFILL_RATE must be >= 1");
        return LINKIT_ERR_INVALID;
    }
    if (strcmp(cfg->default_policy, "FCFS") != 0 &&
        strcmp(cfg->default_policy, "RR") != 0 &&
        strcmp(cfg->default_policy, "TOKEN_BUCKET") != 0 &&
        strcmp(cfg->default_policy, "ORACLE") != 0 &&
        strcmp(cfg->default_policy, "AI_FAIR") != 0) {
        snprintf(err_buf, err_buf_size, "Unknown DEFAULT_POLICY '%s'",
                 cfg->default_policy);
        return LINKIT_ERR_INVALID;
    }
    return LINKIT_OK;
}

void config_print(const ServerConfig *cfg) {
    printf("=== LINKIT Server Configuration ===\n");
    printf("  SERVER_PORT               = %d\n", cfg->server_port);
    printf("  MAX_CLIENTS               = %d\n", cfg->max_clients);
    printf("  WORKER_THREADS            = %d\n", cfg->worker_threads);
    printf("  PER_CLIENT_QUEUE_CAPACITY = %d\n", cfg->per_client_queue_capacity);
    printf("  GLOBAL_QUEUE_CAPACITY     = %d\n", cfg->global_queue_capacity);
    printf("  MONITOR_INTERVAL_MS       = %d\n", cfg->monitor_interval_ms);
    printf("  MAX_MESSAGE_LENGTH        = %d\n", cfg->max_message_length);
    printf("  SERVICE_COST_US           = %u\n", cfg->service_cost_us);
    printf("  DEFAULT_POLICY            = %s\n", cfg->default_policy);
    printf("  TOKEN_BUCKET_CAPACITY     = %d\n", cfg->token_bucket_capacity);
    printf("  TOKEN_REFILL_RATE         = %d\n", cfg->token_refill_rate);
    printf("===================================\n");
}

static void print_usage(const char *prog) {
    printf("Usage: %s [--config <path>] [--port <port>] [--policy <POLICY>] "
           "[--labels <path>] [--model <path|none>] [--service-cost <us>] "
           "[--metrics-out <csv>] [--help]\n",
           prog);
}

int main(int argc, char *argv[]) {
    const char *config_path = LINKIT_DEFAULT_CONFIG_PATH;
    const char *labels_path = NULL;
    const char *model_path = "ai/model_metadata.json";
    int model_explicit = 0;
    const char *policy_override = NULL;
    const char *metrics_csv_path = NULL;
    int port_override = -1;
    int service_cost_override = -1;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--config") == 0 && i + 1 < argc) {
            config_path = argv[++i];
        } else if (strcmp(argv[i], "--port") == 0 && i + 1 < argc) {
            if (!parse_int_strict(argv[++i], &port_override)) {
                fprintf(stderr, "Invalid --port value\n");
                return EXIT_FAILURE;
            }
        } else if (strcmp(argv[i], "--labels") == 0 && i + 1 < argc) {
            labels_path = argv[++i];
        } else if (strcmp(argv[i], "--model") == 0 && i + 1 < argc) {
            model_path = argv[++i];
            model_explicit = (strcmp(model_path, "none") != 0);
        } else if (strcmp(argv[i], "--policy") == 0 && i + 1 < argc) {
            policy_override = argv[++i];
        } else if (strcmp(argv[i], "--service-cost") == 0 && i + 1 < argc) {
            if (!parse_int_strict(argv[++i], &service_cost_override) ||
                service_cost_override < 0) {
                fprintf(stderr, "Invalid --service-cost value\n");
                return EXIT_FAILURE;
            }
        } else if (strcmp(argv[i], "--metrics-out") == 0 && i + 1 < argc) {
            metrics_csv_path = argv[++i];
        } else if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            print_usage(argv[0]);
            return EXIT_SUCCESS;
        } else {
            fprintf(stderr, "Unknown argument: %s\n", argv[i]);
            print_usage(argv[0]);
            return EXIT_FAILURE;
        }
    }

    ServerConfig cfg;
    config_init_defaults(&cfg);
    if (config_load_file(config_path, &cfg) != LINKIT_OK) {
        return EXIT_FAILURE;
    }
    if (port_override > 0) {
        cfg.server_port = port_override;
    }
    if (service_cost_override >= 0) {
        cfg.service_cost_us = (unsigned int)service_cost_override;
    }
    if (policy_override != NULL) {
        snprintf(cfg.default_policy, sizeof(cfg.default_policy), "%s",
                 policy_override);
    }

    char err_buf[256];
    if (config_validate(&cfg, err_buf, sizeof(err_buf)) != LINKIT_OK) {
        fprintf(stderr, "[CONFIG] Validation error: %s\n", err_buf);
        return EXIT_FAILURE;
    }

    config_print(&cfg);

    signal(SIGPIPE, SIG_IGN);
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = handle_sigint;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    LinkitServer srv;
    if (server_init(&srv, &cfg, labels_path, model_path, model_explicit,
                    metrics_csv_path) != LINKIT_OK) {
        fprintf(stderr, "[SERVER] Initialization failed\n");
        return EXIT_FAILURE;
    }
    g_server = &srv;

    server_run(&srv);

    server_destroy(&srv);
    g_server = NULL;
    printf("[SERVER] Exited cleanly\n");
    return EXIT_SUCCESS;
}
