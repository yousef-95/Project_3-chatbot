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
#include <pthread.h>

#define LISTENQ 1024
#define MAX_CLIENT 10
#define MODE_BOT   0
#define MODE_HUMAN 1
#define MODE_LLM   2
typedef struct sockaddr SA;

typedef struct{
    int fd;     //This client's socket (connfd). Used to recv_msg from them and send_msg to them
    int active;     //Seat status: 1 = a user is connected in this slot, 0 = empty slot.
    char nickname[64];      //The user's nickname ("yousef"), used for /pair <user>, chat labels, and logs.
    int mode;       //Which mode this user is currently using (MODE_BOT = 0, MODE_HUMAN = 1, or MODE_LLM = 2).
    int partner_fd;     //In Human mode, the partner's socket (fd) so you know where to forward messages; -1 if not paired with anyone.
    int pending_from_fd;    //socket of whoever invited me, or -1 if none
} client_t;

client_t clients[MAX_CLIENT];       // creates an array holds clients
pthread_mutex_t client_mutex = PTHREAD_MUTEX_INITIALIZER;       //start unlock and it uses to never mess up 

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


void *handle_client(void *vargp){
    client_t *me = (client_t *)vargp;
    int connfd = me->fd;
 
    char nick[64];      //if /pair write in same time it will cause problem
    memset(nick , 0 , sizeof(nick));

    if (recv_msg(connfd , nick , sizeof(nick)) <= 0){
        pthread_mutex_lock(&client_mutex);
        perror("error in nickname");
        me->active = 0;
        me->fd = -1;
        pthread_mutex_unlock(&client_mutex);
        close(connfd);
        return NULL;
    }
    
    pthread_mutex_lock(&client_mutex);
    snprintf(me->nickname , sizeof(me->nickname) , "%s" , nick);
    pthread_mutex_unlock(&client_mutex);

    write_log(me->nickname, "CONNECT", "connected");

    char welcome[128];
    snprintf(welcome , sizeof(welcome) , "Hi %s Welcome to relaybot." , me->nickname); 
    if (send_msg(connfd , welcome , strlen(welcome)) < 0){
        pthread_mutex_lock(&client_mutex);
        perror("error in welcome");
        me->active = 0;
        me->fd = -1;
        pthread_mutex_unlock(&client_mutex);
        close(connfd);
        return NULL;
    }

    while (1){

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

        char ch_mode[128];
        char notice[128];

        if (strncmp(msg , "/mode bot" , 9) == 0){
            pthread_mutex_lock(&client_mutex);
            int old_pfd = me->partner_fd;
            if (me->partner_fd != -1){
                me->partner_fd = -1;
            }

            me->mode = MODE_BOT;
            pthread_mutex_unlock(&client_mutex);
            
            if (old_pfd != -1){
                snprintf(notice, sizeof(notice), "REPLAY %s left Human mode.", me->nickname);
                send_msg(old_pfd , notice , strlen(notice));
            }
            snprintf(ch_mode , sizeof(ch_mode) , "REPLAY Switched to BOT mode.");
            if (send_msg(connfd , ch_mode , strlen(ch_mode)) < 0){
                perror("ERROR change to mode bot");
                break;
            }
        }

        else if (strncmp(msg , "/mode human" , 11) == 0){
            pthread_mutex_lock(&client_mutex);
            me->mode = MODE_HUMAN;
            pthread_mutex_unlock(&client_mutex);

            snprintf(ch_mode , sizeof(ch_mode) , "REPLAY Switched to HUMAN mode. Use /pair <user>.");
            if (send_msg(connfd , ch_mode , strlen(ch_mode)) < 0){
                perror("ERROR change to human mode");
                break;
            }
        }

        else if (strncmp(msg , "/pair " , 6) == 0){
            char *target_n = msg + 6;
            pthread_mutex_lock(&client_mutex);
            if (strcmp(msg + 6 , me->nickname) == 0){
                perror("same client");
                pthread_mutex_unlock(&client_mutex);
                continue;
            }
            int target_idx = -1;
            for (int i = 0 ; i < MAX_CLIENT ; i++){
                if (client[i].active == 1 && strcmp(client[i].nickname , target_n) == 0){
                    target_idx = i;
                }
            }
            if (target_idx == -1){
                pthread_mutex_unlock(&client_mutex);
                perror("target name not found");
                continue;
            }
            else{
                if (partner_fd == -1 && pending_from_fd == -1){
                    client[target_idx].pending_from_fd = connfd;
                    pthread_mutex_unlock(&client_mutex);
                }
                else{
                    perror("partner and pending");
                    pthread_mutex_unlock(&client_mutex);
                    continue;
                }
            }
        }

        else if (strncmp(msg , "/accept" , 7) == 0){

        }

        else if (strncmp(msg , "/reject" , 7) == 0){

        }

        else if (strncmp(msg , "/llm " , 5) == 0){
            
        }

/*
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
        }*/
    }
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
    pthread_t tid;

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
        int slot = -1;
        pthread_mutex_lock(&client_mutex);

        for (int i = 0 ; i < MAX_CLIENT-1 ; i++){
            if (client[i].active == 0){
                slot = i;
                client[i].active = 1;
                client[i].fd = connfd;
                client[i].mode = MODE_BOT;  //start with bot mode
                client[i].partner_fd = -1;      //for client changes to pair ,so if -1 means alone and if num it will the num of socket client try to connect with
                client[i].nickname[0] = '\0';   // clears the name to empty if there a name before
                client[i].pending_from_fd = -1;
                break;
            }
        }
        pthread_mutex_unlock(&client_mutex);
        if (slot == -1){
            send_msg(connfd , "ERROR server full" , 17);
            close (connfd);
            continue;
        }
        else {
            pthread_create(&tid , NULL , handle_client , &clients[slot]);
            pthread_detach(tid);    // to remove tid from memory after finish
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
