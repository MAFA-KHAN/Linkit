#ifndef LINKIT_ADMIN_H
#define LINKIT_ADMIN_H

#include "server.h"
#include <pthread.h>
#include <stdio.h>

typedef struct {
    LinkitServer *srv;
    pthread_t thread;
    int started;
} AdminConsole;

int admin_console_start(AdminConsole *admin, LinkitServer *srv);
void admin_console_stop_and_join(AdminConsole *admin);
int admin_execute_command(LinkitServer *srv, const char *line, FILE *out);

#endif /* LINKIT_ADMIN_H */
