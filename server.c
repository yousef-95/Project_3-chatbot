#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <unistd.h>
#include "rio.h"
#include "chatbot.h"
#include <errno.h>
#include <arpa/inet.h>
#include <signal.h>

//#define MAXLINE 1024
#define LISTENQ 1024
typedef struct sockaddr SA;

int open_listenfd(int port){
    int listenfd;
    struct sockaddr_in serveraddr;
    int opt = 1;

    if ((listenfd = socket(AF_INET , SOCK_STREAM , 0)) < 0){
        perror("socket");
        exit(1);
    }

    memset(&serveraddr , 0 , sizeof(serveraddr));
    serveraddr.sin_family = AF_INET;
    serveraddr.sin_addr.s_addr = htonl(INADDR_ANY);
    serveraddr.sin_port = htons(port);
    setsockopt(listenfd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));  //Without it, if you stop your server (Ctrl+C) and restart it quickly, bind() will fail with "Address already in use" for ~1 minute 

    if (bind(listenfd , (SA *)&serveraddr , sizeof(serveraddr)) < 0){
        perror("bind");
        exit(1);
    }

    if (listen(listenfd , LISTENQ) < 0){
        perror("listen");
        exit(1);
    }
    return listenfd;
}

int main(int argc , char ** argv){
    int listenfd;
    int connfd;
    int port;
    socklen_t clientlen;
    struct sockaddr_in serveraddr;
    char nickname[64];     
    char buffer[MAX_MSG + 1];   // declare them using MAX_MSG + 1 (the + 1 leaves room for '\0')
    char replay[MAX_MSG + 1];

    if (argc != 2){
        fprintf(stderr, "Usage: %s <port>\n", argv[0]);
        exit(1);
    }

    signal(SIGPIPE , SIG_IGN);  // it happens when client click ctrl+c , in the same time the server is send_msg and will ignore ctrl+c and return -1 for send_msg
    port = atoi(argv[1]);
    listenfd = open_listenfd(port);
    bot_load("responses.txt");   // without these two funs the server will has to open the file and read from disk and close over and over 
    load_allowlist("allowlist.conf");

    while(1){
        clientlen = sizeof(serveraddr);
        if ((connfd = accept(listenfd , (SA*)&serveraddr , &clientlen)) < 0 ){
            perror("accept");
            continue;   //Instead of exit(1); when accept() fails, use continue; so one bad connection attempt doesn't shut down the whole server
        }
        memset(nickname , 0 , sizeof(nickname));
        if (recv_msg(connfd , nickname , sizeof(nickname)) <= 0){
            close(connfd);
            continue;
        }

        char welcome[128];   //
        snprintf(welcome , sizeof(welcome) , "Hi %s Welcome to relaybot." , nickname); // without n in snprintf writes past the end of the array into other memory (buffer overflow)
        if (send_msg(connfd , welcome , strlen(welcome)) < 0){
            close(connfd);
            continue;
        }

        while(1){

            memset(buffer , 0 , sizeof(buffer));
            memset(replay , 0 , sizeof(replay)); //they keep whatever text was in them from the previous turn until you overwrite or clear them

            if (recv_msg(connfd , buffer , sizeof(buffer)) <= 0){
                break;
            }
            if (strcmp(buffer , "QUIT") == 0){  //when user types (quit) it goes inside buffer and strcmp return 0 when its equal
                printf("Client %s quit.\n", nickname);
                break;
            }

            char *msg = buffer;
            if (strncmp(buffer , "MSG " , 4) == 0){
                msg = buffer + 4;
            }
            if (msg[0] != '!'){
                bot_reply(msg , replay , sizeof(replay)); // tells Person 3 the max size of reply so their code never overflows your array
            }
            else{
                run_cmd(msg+1 , replay , sizeof(replay)); 
            }
            if (replay[0] == '\0'){
                snprintf(replay , sizeof(replay) , "(no output)");
            }
            char out[MAX_MSG + 1];  // to hold the REPLAY and the replay from the bot
            snprintf(out , sizeof(out) , "REPLY %.*s" , MAX_MSG - 6 , replay); //.* read after MAX-6 (-6 because of REPLAY 6 characters)
            if (send_msg(connfd , out , strlen(out)) < 0){
                perror("REPLAY TO CLIENT");
                break;
            }
        }
        close(connfd);
    }
}
