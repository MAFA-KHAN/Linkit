#include "client.h"
#include "protocol.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static void test_username_validation(void) {
    assert(protocol_validate_username("Maham") == 1);
    assert(protocol_validate_username("Zainab_01") == 1);
    assert(protocol_validate_username("Bursty-User-99") == 1);
    assert(protocol_validate_username("12345678901234567890123456789012") == 1); /* 32 */

    assert(protocol_validate_username(NULL) == 0);
    assert(protocol_validate_username("") == 0);
    assert(protocol_validate_username("123456789012345678901234567890123") == 0); /* 33 */
    assert(protocol_validate_username("bad user") == 0);
    assert(protocol_validate_username("user@1") == 0);
    assert(protocol_validate_username("user/1") == 0);
    assert(protocol_validate_username("user\n") == 0);
    printf("[PASS] test_username_validation\n");
}

static void test_message_validation(void) {
    assert(protocol_validate_message("Hello world!", 1024) == 1);
    assert(protocol_validate_message("a", 1024) == 1);

    char max_msg[1025];
    memset(max_msg, 'x', 1024);
    max_msg[1024] = '\0';
    assert(protocol_validate_message(max_msg, 1024) == 1);

    char over_msg[1026];
    memset(over_msg, 'x', 1025);
    over_msg[1025] = '\0';
    assert(protocol_validate_message(over_msg, 1024) == 0);

    assert(protocol_validate_message(NULL, 1024) == 0);
    assert(protocol_validate_message("", 1024) == 0);
    assert(protocol_validate_message("   \t  ", 1024) == 0);
    assert(protocol_validate_message("hi\nthere", 1024) == 0);
    assert(protocol_validate_message("hi\rthere", 1024) == 0);
    assert(protocol_validate_message("hi\x01there", 1024) == 0);
    printf("[PASS] test_message_validation\n");
}

static void test_command_parsing(void) {
    ParsedCommand cmd;
    char err[256];

    assert(protocol_parse_command("REGISTER Maham", 1024, &cmd, err, sizeof(err)) ==
           LINKIT_OK);
    assert(cmd.type == CMD_REGISTER);
    assert(strcmp(cmd.target, "Maham") == 0);

    assert(protocol_parse_command("REGISTER", 1024, &cmd, err, sizeof(err)) ==
           LINKIT_ERR_INVALID);
    assert(protocol_parse_command("REGISTER bad name", 1024, &cmd, err, sizeof(err)) ==
           LINKIT_ERR_INVALID);

    assert(protocol_parse_command("ALL Hello everyone!", 1024, &cmd, err, sizeof(err)) ==
           LINKIT_OK);
    assert(cmd.type == CMD_ALL);
    assert(strcmp(cmd.content, "Hello everyone!") == 0);

    assert(protocol_parse_command("ALL", 1024, &cmd, err, sizeof(err)) ==
           LINKIT_ERR_INVALID);
    assert(protocol_parse_command("ALL    ", 1024, &cmd, err, sizeof(err)) ==
           LINKIT_ERR_INVALID);

    assert(protocol_parse_command("MSG Zainab Hi Zainab", 1024, &cmd, err, sizeof(err)) ==
           LINKIT_OK);
    assert(cmd.type == CMD_MSG);
    assert(strcmp(cmd.target, "Zainab") == 0);
    assert(strcmp(cmd.content, "Hi Zainab") == 0);

    assert(protocol_parse_command("MSG Zainab", 1024, &cmd, err, sizeof(err)) ==
           LINKIT_ERR_INVALID);
    assert(protocol_parse_command("MSG", 1024, &cmd, err, sizeof(err)) ==
           LINKIT_ERR_INVALID);

    assert(protocol_parse_command("USERS", 1024, &cmd, err, sizeof(err)) == LINKIT_OK);
    assert(cmd.type == CMD_USERS);

    assert(protocol_parse_command("QUIT", 1024, &cmd, err, sizeof(err)) == LINKIT_OK);
    assert(cmd.type == CMD_QUIT);

    assert(protocol_parse_command("FOO bar", 1024, &cmd, err, sizeof(err)) ==
           LINKIT_ERR_INVALID);
    printf("[PASS] test_command_parsing\n");
}

static void test_socket_line_framing(void) {
    int fds[2];
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);

    assert(protocol_send_line(fds[0], "REGISTER Maham") == LINKIT_OK);
    assert(protocol_send_all(fds[0], "ALL hello\r\n", 11) == LINKIT_OK);

    /* Oversized line (> 64 bytes for small test buffer) followed by normal line */
    char big[100];
    memset(big, 'A', 98);
    big[98] = '\n';
    big[99] = '\0';
    assert(protocol_send_all(fds[0], big, 99) == LINKIT_OK);
    assert(protocol_send_line(fds[0], "QUIT") == LINKIT_OK);
    close(fds[0]);

    char buf[64];
    assert(protocol_recv_line(fds[1], buf, sizeof(buf)) == 14);
    assert(strcmp(buf, "REGISTER Maham") == 0);

    assert(protocol_recv_line(fds[1], buf, sizeof(buf)) == 9);
    assert(strcmp(buf, "ALL hello") == 0);

    assert(protocol_recv_line(fds[1], buf, sizeof(buf)) == -2);

    assert(protocol_recv_line(fds[1], buf, sizeof(buf)) == 4);
    assert(strcmp(buf, "QUIT") == 0);

    assert(protocol_recv_line(fds[1], buf, sizeof(buf)) == -1);
    close(fds[1]);
    printf("[PASS] test_socket_line_framing\n");
}

static void test_client_manager_lifecycle(void) {
    ClientManager mgr;
    assert(client_manager_init(&mgr, 2) == LINKIT_OK);

    int sp1[2], sp2[2], sp3[2];
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, sp1) == 0);
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, sp2) == 0);
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, sp3) == 0);

    int id1 = -1, id2 = -1, id3 = -1;
    assert(client_add(&mgr, sp1[0], "127.0.0.1:1001", &id1) == LINKIT_OK);
    assert(client_add(&mgr, sp2[0], "127.0.0.1:1002", &id2) == LINKIT_OK);
    assert(client_add(&mgr, sp3[0], "127.0.0.1:1003", &id3) == LINKIT_ERR_FULL);
    close(sp3[0]);
    close(sp3[1]);

    assert(client_register(&mgr, id1, "Maham") == LINKIT_OK);
    assert(client_register(&mgr, id2, "Maham") == LINKIT_ERR_DUPLICATE);
    assert(client_register(&mgr, id2, "Zainab") == LINKIT_OK);
    assert(client_register(&mgr, id1, "Other") == LINKIT_ERR_INVALID);

    char users[256];
    assert(client_format_users(&mgr, users, sizeof(users)) == LINKIT_OK);
    assert(strcmp(users, "USERS Maham,Zainab") == 0);

    assert(client_broadcast_chat(&mgr, "Maham", "Hello!", id1) == 1);
    char rx[256];
    assert(protocol_recv_line(sp2[1], rx, sizeof(rx)) > 0);
    assert(strcmp(rx, "CHAT Maham Hello!") == 0);

    assert(client_send_private(&mgr, "Zainab", "Maham", "Secret") == LINKIT_OK);
    assert(protocol_recv_line(sp1[1], rx, sizeof(rx)) > 0);
    assert(strcmp(rx, "PM Zainab Secret") == 0);

    assert(client_send_private(&mgr, "Zainab", "Ghost", "Hi") == LINKIT_ERR_NOT_FOUND);

    client_remove(&mgr, id1);
    assert(client_format_users(&mgr, users, sizeof(users)) == LINKIT_OK);
    assert(strcmp(users, "USERS Zainab") == 0);

    /* Reconnect using freed slot & username */
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, sp3) == 0);
    assert(client_add(&mgr, sp3[0], "127.0.0.1:1004", &id3) == LINKIT_OK);
    assert(client_register(&mgr, id3, "Maham") == LINKIT_OK);

    close(sp1[1]);
    close(sp2[1]);
    close(sp3[1]);
    client_manager_destroy(&mgr);
    printf("[PASS] test_client_manager_lifecycle\n");
}

int main(void) {
    test_username_validation();
    test_message_validation();
    test_command_parsing();
    test_socket_line_framing();
    test_client_manager_lifecycle();
    printf("All protocol and client manager unit tests passed.\n");
    return 0;
}
