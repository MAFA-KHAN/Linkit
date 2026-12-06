#include "logger.h"
#include "common.h"

#include <errno.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static void run_logger_child(int read_fd, const char *log_path) {
    /* Ignore SIGINT/SIGTERM in the logger child so parent shutdown logs flush
       before the parent closes the pipe write end (EOF). */
    signal(SIGINT, SIG_IGN);
    signal(SIGTERM, SIG_IGN);

    FILE *fp = fopen(log_path, "a");
    if (fp == NULL) {
        fprintf(stderr, "[LOGGER CHILD] Failed to open '%s': %s\n",
                log_path, strerror(errno));
        close(read_fd);
        _exit(1);
    }

    char buf[1024];
    while (1) {
        ssize_t n = read(read_fd, buf, sizeof(buf));
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            break;
        }
        if (n == 0) {
            break;
        }
        fwrite(buf, 1, (size_t)n, fp);
        fflush(fp);
    }

    fflush(fp);
    fclose(fp);
    close(read_fd);
    _exit(0);
}

int logger_init(Logger *logger, const char *log_path) {
    if (logger == NULL || log_path == NULL) {
        return LINKIT_ERR_INVALID;
    }
    memset(logger, 0, sizeof(*logger));
    logger->pipe_write_fd = -1;
    logger->child_pid = -1;
    snprintf(logger->log_path, sizeof(logger->log_path), "%s", log_path);

    if (pthread_mutex_init(&logger->write_lock, NULL) != 0) {
        return LINKIT_ERR_MEMORY;
    }

    int pipefd[2];
    if (pipe(pipefd) != 0) {
        perror("pipe");
        pthread_mutex_destroy(&logger->write_lock);
        return LINKIT_ERR_IO;
    }

    pid_t pid = fork();
    if (pid < 0) {
        perror("fork");
        close(pipefd[0]);
        close(pipefd[1]);
        pthread_mutex_destroy(&logger->write_lock);
        return LINKIT_ERR_IO;
    }

    if (pid == 0) {
        close(pipefd[1]);
        run_logger_child(pipefd[0], logger->log_path);
        _exit(0);
    }

    close(pipefd[0]);
    logger->pipe_write_fd = pipefd[1];
    logger->child_pid = pid;
    logger->active = 1;
    return LINKIT_OK;
}

void logger_log(Logger *logger, const char *level, const char *fmt, ...) {
    if (logger == NULL || level == NULL || fmt == NULL) {
        return;
    }

    time_t now = time(NULL);
    struct tm tm_now;
    localtime_r(&now, &tm_now);
    char ts[32];
    strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", &tm_now);

    char msg_buf[1024];
    va_list args;
    va_start(args, fmt);
    vsnprintf(msg_buf, sizeof(msg_buf), fmt, args);
    va_end(args);

    char line[1200];
    int len = snprintf(line, sizeof(line), "[%s] [%s] %s\n", ts, level, msg_buf);
    if (len <= 0) {
        return;
    }
    if ((size_t)len >= sizeof(line)) {
        len = (int)(sizeof(line) - 1);
        line[len - 1] = '\n';
    }

    pthread_mutex_lock(&logger->write_lock);
    if (!logger->active || logger->pipe_write_fd < 0) {
        pthread_mutex_unlock(&logger->write_lock);
        return;
    }

    size_t written = 0;
    while (written < (size_t)len) {
        ssize_t n = write(logger->pipe_write_fd, line + written, (size_t)len - written);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            /* Handle broken pipe if logger child terminated unexpectedly. */
            fprintf(stderr, "[LOGGER] Pipe write failed (%s); disabling pipe logger.\n",
                    strerror(errno));
            close(logger->pipe_write_fd);
            logger->pipe_write_fd = -1;
            logger->active = 0;
            break;
        }
        written += (size_t)n;
    }
    pthread_mutex_unlock(&logger->write_lock);
}

int logger_shutdown(Logger *logger) {
    if (logger == NULL) {
        return LINKIT_ERR_INVALID;
    }

    pthread_mutex_lock(&logger->write_lock);
    logger->active = 0;
    if (logger->pipe_write_fd >= 0) {
        close(logger->pipe_write_fd);
        logger->pipe_write_fd = -1;
    }
    pid_t pid = logger->child_pid;
    logger->child_pid = -1;
    pthread_mutex_unlock(&logger->write_lock);

    int exit_rc = LINKIT_OK;
    if (pid > 0) {
        int status = 0;
        while (waitpid(pid, &status, 0) < 0) {
            if (errno != EINTR) {
                exit_rc = LINKIT_ERR_IO;
                break;
            }
        }
    }

    pthread_mutex_destroy(&logger->write_lock);
    return exit_rc;
}
