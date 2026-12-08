#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <netdb.h>
#include <sys/socket.h>
#include "rio.h"

#define DEFAULT_PORT "8080"

//creating socket with port & addr
static int open_clientfd(const char *host, const char *port)
{
    struct addrinfo hints, *list, *p;
    int fd = -1, rc;

    memset(&hints, 0, sizeof(hints));
    hints.ai_family   = AF_UNSPEC;        //IPv
    hints.ai_socktype = SOCK_STREAM;      //TCP
    hints.ai_flags    = AI_NUMERICSERV;   //Port

    if ((rc = getaddrinfo(host, port, &hints, &list)) != 0) {
        fprintf(stderr, "getaddrinfo: %s\n", gai_strerror(rc));
        return -1;
    }
    for (p = list; p; p = p->ai_next) {
        if ((fd = socket(p->ai_family, p->ai_socktype, p->ai_protocol)) < 0)
            continue;
        if (connect(fd, p->ai_addr, p->ai_addrlen) == 0)
            break;
        close(fd);
        fd = -1;
    }
    freeaddrinfo(list);
    return fd;
}

int main(int argc, char **argv)
{
    if (argc < 2 || argc > 3) {
        fprintf(stderr, "usage: %s <host> [port]\n", argv[0]);
        return 1;
    }
    const char *host = argv[1];
    const char *port = (argc == 3) ? argv[2] : DEFAULT_PORT;

    //host can't be only a number (ex: ./relay 8888)
    if (strspn(host, "0123456789") == strlen(host)) {
        fprintf(stderr, "error: missing host\nusage: %s <host> [port]\n", argv[0]);
        return 1;
    }

    signal(SIGPIPE, SIG_IGN);

    int fd = open_clientfd(host, port);
    if (fd < 0) {
        fprintf(stderr, "error: could not connect to %s:%s\n", host, port);
        return 1;
    }
    printf("Connected to %s:%s.\n", host, port);

    char input[MAX_MSG];
    char out[MAX_MSG + 1];
    char reply[MAX_MSG + 1];
    char nickname[64];

    do {
        printf("Enter your nickname: ");
        fflush(stdout);
        if (fgets(input, sizeof(input), stdin) == NULL) {
            close(fd);
            return 0;
        }
        input[strcspn(input, "\r\n")] = '\0';
        if (strlen(input) >= sizeof(nickname)) {
            printf("Nickname too long (max %zu characters).\n", sizeof(nickname) - 1);
            input[0] = '\0';
        }
    } while (input[0] == '\0');
    snprintf(nickname, sizeof(nickname), "%.63s", input);

    if (send_msg(fd, nickname, strlen(nickname)) < 0) {
        fprintf(stderr, "error: failed to send nickname\n");
        close(fd);
        return 1;
    }
    if (recv_msg(fd, reply, sizeof(reply)) <= 0) {
        fprintf(stderr, "error: no welcome from server\n");
        close(fd);
        return 1;
    }

    printf("%s\n", strncmp(reply, "REPLY ", 6) == 0 ? reply + 6 : reply);
    printf("Type a message, or 'quit' to exit.\n");

    //chat loop
    while (1) {
        printf("%s> ", nickname);
        fflush(stdout);

        if (fgets(input, sizeof(input) - 4, stdin) == NULL) {   //ctrl+d
            send_msg(fd, "QUIT", 4);
            break;
        }
        input[strcspn(input, "\r\n")] = '\0';
        if (input[0] == '\0') continue;

        if (strcmp(input, "quit") == 0 || strcmp(input, "QUIT") == 0) {
            send_msg(fd, "QUIT", 4);
            break;
        }

        int len = snprintf(out, sizeof(out), "MSG %s", input);
        if (send_msg(fd, out, (size_t)len) < 0) {
            fprintf(stderr, "error: failed to send (server closed?)\n");
            break;
        }

        ssize_t n = recv_msg(fd, reply, sizeof(reply));
        if (n == 0) {
            fprintf(stderr, "error: server closed the connection\n");
            break;
        }
        if (n < 0) {
            fprintf(stderr, "error: bad or incomplete reply from server\n");
            break;
        }

        if (strncmp(reply, "REPLY ", 6) == 0)
            printf("bot> %s\n", reply + 6);
        else if (strncmp(reply, "ERROR", 5) == 0)
            printf("[server error] %s\n", reply[5] ? reply + 6 : "unknown");
        else
            printf("[unknown response] %s\n", reply);
    }

    close(fd);
    printf("Disconnected.\n");
    return 0;
}
