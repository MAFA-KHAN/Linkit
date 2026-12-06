#include "client_config.h"

#include <arpa/inet.h>
#include <errno.h>
#include <netdb.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static volatile sig_atomic_t g_client_running = 1;
static volatile sig_atomic_t g_quit_requested = 0;
static int g_sock_fd = -1;

static void handle_sigint(int sig) {
    (void)sig;
    g_client_running = 0;
    g_quit_requested = 1;
    if (g_sock_fd >= 0) {
        shutdown(g_sock_fd, SHUT_RDWR);
    }
}

static int send_all_bytes(int fd, const char *buf, size_t len) {
    size_t sent = 0;
    while (sent < len) {
        ssize_t n = send(fd, buf + sent, len - sent, MSG_NOSIGNAL);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        if (n == 0) {
            return -1;
        }
        sent += (size_t)n;
    }
    return 0;
}

static int send_line(int fd, const char *line) {
    char out[CLIENT_LINE_BUF_SIZE + 2];
    size_t len = strlen(line);
    if (len > CLIENT_LINE_BUF_SIZE) {
        len = CLIENT_LINE_BUF_SIZE;
    }
    memcpy(out, line, len);
    out[len] = '\n';
    return send_all_bytes(fd, out, len + 1);
}

static int recv_line(int fd, char *buf, size_t max_len) {
    size_t pos = 0;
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
        if (pos < max_len - 1) {
            buf[pos++] = ch;
        }
    }
    buf[pos] = '\0';
    return (int)pos;
}

static void print_server_line(const char *line) {
    if (strncmp(line, "CHAT ", 5) == 0) {
        const char *rest = line + 5;
        const char *sp = strchr(rest, ' ');
        if (sp != NULL) {
            printf("\n[PUBLIC] %.*s: %s\n> ", (int)(sp - rest), rest, sp + 1);
            fflush(stdout);
            return;
        }
    } else if (strncmp(line, "PM ", 3) == 0) {
        const char *rest = line + 3;
        const char *sp = strchr(rest, ' ');
        if (sp != NULL) {
            printf("\n[PRIVATE from %.*s] %s\n> ", (int)(sp - rest), rest, sp + 1);
            fflush(stdout);
            return;
        }
    } else if (strncmp(line, "USERS ", 6) == 0) {
        const char *list = line + 6;
        printf("\n[ONLINE USERS] %s\n> ", (*list != '\0') ? list : "(none)");
        fflush(stdout);
        return;
    } else if (strncmp(line, "OK ", 3) == 0) {
        printf("\n[OK] %s\n> ", line + 3);
        fflush(stdout);
        return;
    } else if (strncmp(line, "ERR ", 4) == 0) {
        printf("\n[ERROR] %s\n> ", line + 4);
        fflush(stdout);
        return;
    } else if (strncmp(line, "INFO ", 5) == 0) {
        printf("\n[SERVER] %s\n> ", line + 5);
        fflush(stdout);
        return;
    }
    printf("\n%s\n> ", line);
    fflush(stdout);
}

static void *receiver_thread(void *arg) {
    (void)arg;
    char line[CLIENT_LINE_BUF_SIZE];
    while (g_client_running) {
        int len = recv_line(g_sock_fd, line, sizeof(line));
        if (len < 0) {
            if (!g_quit_requested && g_client_running) {
                printf("\n[DISCONNECTED] Server closed connection.\n");
                fflush(stdout);
            }
            g_client_running = 0;
            break;
        }
        print_server_line(line);
    }
    return NULL;
}

static int connect_to_server(const char *host, int port) {
    struct addrinfo hints;
    struct addrinfo *res = NULL;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    char port_str[16];
    snprintf(port_str, sizeof(port_str), "%d", port);

    int gai = getaddrinfo(host, port_str, &hints, &res);
    if (gai != 0) {
        fprintf(stderr, "getaddrinfo(%s:%d): %s\n", host, port, gai_strerror(gai));
        return -1;
    }

    int fd = -1;
    for (struct addrinfo *p = res; p != NULL; p = p->ai_next) {
        fd = socket(p->ai_family, p->ai_socktype, p->ai_protocol);
        if (fd < 0) {
            continue;
        }
        if (connect(fd, p->ai_addr, p->ai_addrlen) == 0) {
            break;
        }
        close(fd);
        fd = -1;
    }

    freeaddrinfo(res);
    return fd;
}

static void print_help(void) {
    printf("Commands:\n");
    printf("  /all <message>            Send a public message\n");
    printf("  /msg <username> <message> Send a private message\n");
    printf("  /users                    List online users\n");
    printf("  /quit                     Disconnect and exit\n");
    printf("  /help                     Show this help\n");
}

int main(int argc, char *argv[]) {
    const char *host = CLIENT_DEFAULT_HOST;
    int port = CLIENT_DEFAULT_PORT;
    char username[64] = "";

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--host") == 0 && i + 1 < argc) {
            host = argv[++i];
        } else if (strcmp(argv[i], "--port") == 0 && i + 1 < argc) {
            port = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--username") == 0 && i + 1 < argc) {
            snprintf(username, sizeof(username), "%s", argv[++i]);
        } else if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            printf("Usage: %s [--host <ip>] [--port <port>] [--username <name>]\n", argv[0]);
            return EXIT_SUCCESS;
        } else {
            fprintf(stderr, "Unknown argument: %s\n", argv[i]);
            return EXIT_FAILURE;
        }
    }

    signal(SIGPIPE, SIG_IGN);
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = handle_sigint;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGINT, &sa, NULL);

    g_sock_fd = connect_to_server(host, port);
    if (g_sock_fd < 0) {
        fprintf(stderr, "Failed to connect to %s:%d\n", host, port);
        return EXIT_FAILURE;
    }

    printf("Connected to LINKIT server at %s:%d\n", host, port);

    /* Read initial server greeting */
    char line[CLIENT_LINE_BUF_SIZE];
    if (recv_line(g_sock_fd, line, sizeof(line)) >= 0) {
        printf("[SERVER] %s\n", strncmp(line, "INFO ", 5) == 0 ? line + 5 : line);
    }

    /* Register username */
    while (g_client_running) {
        if (username[0] == '\0') {
            printf("Enter username: ");
            fflush(stdout);
            if (fgets(username, sizeof(username), stdin) == NULL) {
                close(g_sock_fd);
                return EXIT_SUCCESS;
            }
            username[strcspn(username, "\r\n")] = '\0';
        }

        char reg_cmd[128];
        snprintf(reg_cmd, sizeof(reg_cmd), "REGISTER %s", username);
        if (send_line(g_sock_fd, reg_cmd) != 0) {
            fprintf(stderr, "Failed to send registration.\n");
            close(g_sock_fd);
            return EXIT_FAILURE;
        }

        if (recv_line(g_sock_fd, line, sizeof(line)) < 0) {
            fprintf(stderr, "Server closed connection during registration.\n");
            close(g_sock_fd);
            return EXIT_FAILURE;
        }

        if (strncmp(line, "OK ", 3) == 0) {
            printf("[OK] %s\n", line + 3);
            break;
        }
        printf("[ERROR] %s\n", strncmp(line, "ERR ", 4) == 0 ? line + 4 : line);
        username[0] = '\0';
    }

    if (!g_client_running) {
        close(g_sock_fd);
        return EXIT_SUCCESS;
    }

    print_help();

    pthread_t rx_tid;
    if (pthread_create(&rx_tid, NULL, receiver_thread, NULL) != 0) {
        fprintf(stderr, "Failed to start receiver thread.\n");
        close(g_sock_fd);
        return EXIT_FAILURE;
    }

    char input[CLIENT_LINE_BUF_SIZE];
    char out_cmd[CLIENT_LINE_BUF_SIZE + 16];
    while (g_client_running) {
        printf("> ");
        fflush(stdout);
        if (fgets(input, sizeof(input), stdin) == NULL) {
            g_quit_requested = 1;
            send_line(g_sock_fd, "QUIT");
            break;
        }
        input[strcspn(input, "\r\n")] = '\0';
        if (input[0] == '\0') {
            continue;
        }

        if (strcmp(input, "/quit") == 0) {
            g_quit_requested = 1;
            send_line(g_sock_fd, "QUIT");
            break;
        } else if (strcmp(input, "/users") == 0) {
            send_line(g_sock_fd, "USERS");
        } else if (strcmp(input, "/help") == 0) {
            print_help();
        } else if (strcmp(input, "/all") == 0) {
            printf("Usage: /all <message>\n");
        } else if (strncmp(input, "/all ", 5) == 0) {
            snprintf(out_cmd, sizeof(out_cmd), "ALL %s", input + 5);
            send_line(g_sock_fd, out_cmd);
        } else if (strcmp(input, "/msg") == 0) {
            printf("Usage: /msg <username> <message>\n");
        } else if (strncmp(input, "/msg ", 5) == 0) {
            snprintf(out_cmd, sizeof(out_cmd), "MSG %s", input + 5);
            send_line(g_sock_fd, out_cmd);
        } else if (input[0] == '/') {
            printf("Unknown command. Type /help for usage.\n");
        } else {
            snprintf(out_cmd, sizeof(out_cmd), "ALL %s", input);
            send_line(g_sock_fd, out_cmd);
        }
    }

    if (!g_quit_requested) {
        shutdown(g_sock_fd, SHUT_RDWR);
    } else {
        shutdown(g_sock_fd, SHUT_WR);
    }
    pthread_join(rx_tid, NULL);
    close(g_sock_fd);
    g_sock_fd = -1;
    return EXIT_SUCCESS;
}
