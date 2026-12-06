#include "protocol.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>

int protocol_send_all(int fd, const char *buf, size_t len) {
    size_t sent = 0;
    while (sent < len) {
        ssize_t n = send(fd, buf + sent, len - sent, MSG_NOSIGNAL);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return LINKIT_ERR_IO;
        }
        if (n == 0) {
            return LINKIT_ERR_IO;
        }
        sent += (size_t)n;
    }
    return LINKIT_OK;
}

int protocol_send_line(int fd, const char *line) {
    if (fd < 0 || line == NULL) {
        return LINKIT_ERR_INVALID;
    }
    char out[LINKIT_MAX_OUT_LINE_LEN + 2];
    size_t len = strlen(line);
    if (len > LINKIT_MAX_OUT_LINE_LEN) {
        len = LINKIT_MAX_OUT_LINE_LEN;
    }
    memcpy(out, line, len);
    out[len] = '\n';
    out[len + 1] = '\0';
    return protocol_send_all(fd, out, len + 1);
}

int protocol_recv_line(int fd, char *buf, size_t max_len) {
    if (fd < 0 || buf == NULL || max_len < 2) {
        return -1;
    }

    size_t pos = 0;
    int oversized = 0;
    char ch = '\0';

    while (1) {
        ssize_t n = recv(fd, &ch, 1, 0);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        if (n == 0) {
            return -1;
        }
        if (ch == '\n') {
            break;
        }
        if (ch == '\r') {
            continue;
        }
        if (!oversized) {
            if (pos < max_len - 1) {
                buf[pos++] = ch;
            } else {
                oversized = 1;
            }
        }
    }

    if (oversized) {
        buf[0] = '\0';
        return -2;
    }

    buf[pos] = '\0';
    return (int)pos;
}

int protocol_validate_username(const char *username) {
    if (username == NULL) {
        return 0;
    }
    size_t len = strlen(username);
    if (len == 0 || len >= LINKIT_MAX_USERNAME_LEN) {
        return 0;
    }
    if (len > 32) {
        return 0;
    }
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)username[i];
        if (!isalnum(c) && c != '_' && c != '-') {
            return 0;
        }
    }
    return 1;
}

int protocol_validate_message(const char *content, int max_len) {
    if (content == NULL || max_len <= 0) {
        return 0;
    }
    size_t len = strlen(content);
    if (len == 0 || (int)len > max_len || len > LINKIT_MAX_MESSAGE_LEN) {
        return 0;
    }
    int has_non_space = 0;
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)content[i];
        if (c == '\r' || c == '\n' || c == '\0') {
            return 0;
        }
        if (c < 32 && c != '\t') {
            return 0;
        }
        if (!isspace(c)) {
            has_non_space = 1;
        }
    }
    return has_non_space;
}

int protocol_parse_command(const char *line, int max_msg_len, ParsedCommand *out,
                           char *err_buf, size_t err_buf_size) {
    if (line == NULL || out == NULL) {
        if (err_buf && err_buf_size > 0) {
            snprintf(err_buf, err_buf_size, "Null command input");
        }
        return LINKIT_ERR_INVALID;
    }

    memset(out, 0, sizeof(*out));
    out->type = CMD_INVALID;

    if (strcmp(line, "USERS") == 0) {
        out->type = CMD_USERS;
        return LINKIT_OK;
    }
    if (strcmp(line, "QUIT") == 0) {
        out->type = CMD_QUIT;
        return LINKIT_OK;
    }
    if (strcmp(line, "REGISTER") == 0) {
        snprintf(err_buf, err_buf_size, "Usage: REGISTER <username>");
        return LINKIT_ERR_INVALID;
    }
    if (strncmp(line, "REGISTER ", 9) == 0) {
        const char *uname = line + 9;
        if (!protocol_validate_username(uname)) {
            snprintf(err_buf, err_buf_size,
                     "Invalid username (1-32 chars: letters, digits, _, -)");
            return LINKIT_ERR_INVALID;
        }
        out->type = CMD_REGISTER;
        snprintf(out->target, sizeof(out->target), "%s", uname);
        return LINKIT_OK;
    }
    if (strcmp(line, "ALL") == 0) {
        snprintf(err_buf, err_buf_size, "Usage: ALL <message>");
        return LINKIT_ERR_INVALID;
    }
    if (strncmp(line, "ALL ", 4) == 0) {
        const char *msg = line + 4;
        if (!protocol_validate_message(msg, max_msg_len)) {
            snprintf(err_buf, err_buf_size,
                     "Invalid message content or length limit exceeded");
            return LINKIT_ERR_INVALID;
        }
        out->type = CMD_ALL;
        snprintf(out->content, sizeof(out->content), "%s", msg);
        return LINKIT_OK;
    }
    if (strcmp(line, "MSG") == 0) {
        snprintf(err_buf, err_buf_size, "Usage: MSG <username> <message>");
        return LINKIT_ERR_INVALID;
    }
    if (strncmp(line, "MSG ", 4) == 0) {
        const char *rest = line + 4;
        const char *space = strchr(rest, ' ');
        if (space == NULL) {
            snprintf(err_buf, err_buf_size, "Usage: MSG <username> <message>");
            return LINKIT_ERR_INVALID;
        }
        size_t target_len = (size_t)(space - rest);
        if (target_len == 0 || target_len >= sizeof(out->target)) {
            snprintf(err_buf, err_buf_size, "Invalid recipient username");
            return LINKIT_ERR_INVALID;
        }
        memcpy(out->target, rest, target_len);
        out->target[target_len] = '\0';
        if (!protocol_validate_username(out->target)) {
            snprintf(err_buf, err_buf_size, "Invalid recipient username");
            return LINKIT_ERR_INVALID;
        }
        const char *msg = space + 1;
        if (!protocol_validate_message(msg, max_msg_len)) {
            snprintf(err_buf, err_buf_size,
                     "Invalid message content or length limit exceeded");
            return LINKIT_ERR_INVALID;
        }
        out->type = CMD_MSG;
        snprintf(out->content, sizeof(out->content), "%s", msg);
        return LINKIT_OK;
    }

    snprintf(err_buf, err_buf_size, "Unknown or malformed command");
    return LINKIT_ERR_INVALID;
}
