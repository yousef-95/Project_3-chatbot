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
    setsockopt(listenfd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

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

void write_log(const char *nick, const char *event, const char *details) {
    FILE *fp = fopen("server.log", "a");
    if (fp == NULL) {
        return;
    }
    fprintf(fp, "[%s] %s: %s\n", nick, event, details);
    fclose(fp);
}

int main(int argc , char ** argv){
    int listenfd;
    int connfd;
    int port;
    socklen_t clientlen;
    struct sockaddr_in serveraddr;
    char nickname[64];     
    char buffer[MAX_MSG + 1];
    char replay[MAX_MSG + 1];

    if (argc != 2){
        fprintf(stderr, "Usage: %s <port>\n", argv[0]);
        exit(1);
    }

    signal(SIGPIPE , SIG_IGN);  
    port = atoi(argv[1]);
    listenfd = open_listenfd(port);
    write_log("SERVER", "START", "----- New Server Session -----");
    bot_load("responses.txt");   
    load_allowlist("allowlist.conf");

    while(1){
        clientlen = sizeof(serveraddr);
        if ((connfd = accept(listenfd , (SA*)&serveraddr , &clientlen)) < 0 ){
            perror("accept");
            continue;   
        }
        memset(nickname , 0 , sizeof(nickname));
        if (recv_msg(connfd , nickname , sizeof(nickname)) <= 0){
            close(connfd);
            continue;
        }

        write_log(nickname, "CONNECT", "connected");

        char welcome[128];
        snprintf(welcome , sizeof(welcome) , "Hi %s Welcome to relaybot." , nickname); 
        if (send_msg(connfd , welcome , strlen(welcome)) < 0){
            close(connfd);
            continue;
        }

        while(1){

            memset(buffer , 0 , sizeof(buffer));
            memset(replay , 0 , sizeof(replay)); 

            if (recv_msg(connfd , buffer , sizeof(buffer)) <= 0){
                break;
            }
            if (strcmp(buffer , "QUIT") == 0){  
                printf("Client %s quit.\n", nickname);
                break;
            }

            char *msg = buffer;
            if (strncmp(buffer , "MSG " , 4) == 0){
                msg = buffer + 4;
            }
            if (msg[0] != '!'){
                bot_reply(msg , replay , sizeof(replay)); 
            }
            else{
                run_cmd(msg+1 , replay , sizeof(replay)); 
            }
            if (replay[0] == '\0'){
                snprintf(replay , sizeof(replay) , "(no output)");
            }
            write_log(nickname, msg, replay);

            char out[MAX_MSG + 1];  
            snprintf(out , sizeof(out) , "REPLY %.*s" , MAX_MSG - 6 , replay); 
            if (send_msg(connfd , out , strlen(out)) < 0){
                perror("REPLAY TO CLIENT");
                break;
            }
        }
        write_log(nickname, "DISCONNECT", "disconnected");
        close(connfd);
    }
}
