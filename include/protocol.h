#ifndef LINKIT_PROTOCOL_H
#define LINKIT_PROTOCOL_H

#include "common.h"
#include <stddef.h>

typedef enum {
    CMD_INVALID = 0,
    CMD_REGISTER,
    CMD_ALL,
    CMD_MSG,
    CMD_USERS,
    CMD_QUIT
} ClientCommandType;

typedef struct {
    ClientCommandType type;
    char target[LINKIT_MAX_USERNAME_LEN];
    char content[LINKIT_MAX_MESSAGE_BUF];
} ParsedCommand;

int protocol_send_all(int fd, const char *buf, size_t len);
int protocol_send_line(int fd, const char *line);
int protocol_recv_line(int fd, char *buf, size_t max_len);

int protocol_validate_username(const char *username);
int protocol_validate_message(const char *content, int max_len);
int protocol_parse_command(const char *line, int max_msg_len, ParsedCommand *out,
                           char *err_buf, size_t err_buf_size);

#endif /* LINKIT_PROTOCOL_H */
