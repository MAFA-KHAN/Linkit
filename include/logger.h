#ifndef LINKIT_LOGGER_H
#define LINKIT_LOGGER_H

#include <pthread.h>
#include <sys/types.h>

typedef struct {
    int pipe_write_fd;
    pid_t child_pid;
    int active;
    char log_path[256];
    pthread_mutex_t write_lock;
} Logger;

int logger_init(Logger *logger, const char *log_path);
void logger_log(Logger *logger, const char *level, const char *fmt, ...);
int logger_shutdown(Logger *logger);

#endif /* LINKIT_LOGGER_H */
