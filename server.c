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
#include "llm.h"
#include <curl/curl.h>

#define LISTENQ 1024

#define MAX_CLIENT 10
#define MODE_BOT   0
#define MODE_HUMAN 1
//#define MODE_LLM   2

typedef struct sockaddr SA;

typedef struct{
    int fd;     //This client's socket (connfd). Used to recv_msg from them and safe_send_msg to them
    int active;     //Seat status: 1 = a user is connected in this slot, 0 = empty slot.
    char nickname[64];      //The user's nickname ("yousef"), used for /pair <user>, chat labels, and logs.
    int mode;       //Which mode this user is currently using (MODE_BOT = 0, MODE_HUMAN = 1, or MODE_LLM = 2).
    int partner_fd;     //In Human mode, the partner's socket (fd) so you know where to forward messages; -1 if not paired with anyone.
    int pending_from_fd;    //socket of whoever invited me, or -1 if none
} client_t;

client_t client[MAX_CLIENT];       // creates an array holds clients
pthread_mutex_t client_mutex = PTHREAD_MUTEX_INITIALIZER;       //start unlock and it uses to never mess up 
pthread_mutex_t log_mutex = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t send_mutex = PTHREAD_MUTEX_INITIALIZER;


int safe_send_msg(int fd, const char *payload, size_t len) {
    pthread_mutex_lock(&send_mutex);
    int rc = safe_send_msg(fd, payload, len);
    pthread_mutex_unlock(&send_mutex);
    return rc;
}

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
    pthread_mutex_lock(&log_mutex);
    FILE *fp = fopen("server.log", "a");
    if (fp == NULL) {
        pthread_mutex_unlock(&log_mutex);
        return;
    }
    fprintf(fp, "[%s] %s: %s\n", nick, event, details);
    fclose(fp);
    pthread_mutex_unlock(&log_mutex);
}


//void LLM_replay()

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
    if (safe_send_msg(connfd , welcome , strlen(welcome)) < 0){
        pthread_mutex_lock(&client_mutex);
        perror("error in welcome");
        me->active = 0;
        me->fd = -1;
        pthread_mutex_unlock(&client_mutex);
        close(connfd);
        return NULL;
    }

    while (1){

        char buffer[MAX_MSG + 1];
        char replay[MAX_MSG + 1];

        memset(buffer , 0 , sizeof(buffer));
        memset(replay , 0 , sizeof(replay)); 

        if (recv_msg(connfd , buffer , sizeof(buffer)) <= 0){
            break;
        }
        if (strcmp(buffer , "QUIT") == 0){  
            printf("Client %s quit.\n", me->nickname);
            break;
        }

        char *msg = buffer;
        if (strncmp(buffer , "MSG " , 4) == 0){
            msg = buffer + 4;
        }

        char ch_mode[128];
        char notice[128];

        if (strcmp(msg , "/mode bot") == 0){
            pthread_mutex_lock(&client_mutex);
            int old_pfd = me->partner_fd;
            if (me->partner_fd != -1){
                me->partner_fd = -1;
                for (int i = 0 ; i < MAX_CLIENT ; i++){
                    if (client[i].active == 1 && client[i].fd == old_pfd){
                        client[i].partner_fd = -1;
                        client[i].mode = MODE_BOT;
                        break;
                    }
                }
            }

            me->mode = MODE_BOT;
            pthread_mutex_unlock(&client_mutex);
            
            if (old_pfd != -1){
                snprintf(notice, sizeof(notice), "REPLY %s left Human mode.", me->nickname);
                safe_send_msg(old_pfd , notice , strlen(notice));
            }
            snprintf(ch_mode , sizeof(ch_mode) , "REPLY Switched to BOT mode.");
            if (safe_send_msg(connfd , ch_mode , strlen(ch_mode)) < 0){
                perror("ERROR change to mode bot");
                break;
            }
            continue;
        }

        else if (strcmp(msg , "/mode human") == 0){
            pthread_mutex_lock(&client_mutex);
            me->mode = MODE_HUMAN;
            pthread_mutex_unlock(&client_mutex);

            snprintf(ch_mode , sizeof(ch_mode) , "REPLY Switched to HUMAN mode. Use /pair <user>.");
            if (safe_send_msg(connfd , ch_mode , strlen(ch_mode)) < 0){
                perror("ERROR change to human mode");
                break;
            }
            continue;
        }

        else if (strncmp(msg , "/pair " , 6) == 0){
            char *target_n = msg + 6;

            if (target_n[0] == '\0'){
                if (safe_send_msg(connfd , "ERROR in /pair <user>" , 21) < 0 ){
                    perror("ERROR NO pair");
                    break;
                }
                continue;
            }

            pthread_mutex_lock(&client_mutex);

            if (me->partner_fd != -1){
                pthread_mutex_unlock(&client_mutex);
                
                snprintf(notice , sizeof(notice) , "ERROR You are already paired.");
                if (safe_send_msg(connfd , notice , strlen(notice)) < 0){
                    perror("ERROR already paired");
                    break;
                }
                continue;
            }

            if (me->mode != MODE_HUMAN) {
                pthread_mutex_unlock(&client_mutex);
                snprintf(notice, sizeof(notice), "ERROR Switch to HUMAN mode first (/mode human).");
                if (safe_send_msg(connfd, notice, strlen(notice)) < 0) {
                    break;
                }
                continue;
            }

            if (strcmp(msg + 6 , me->nickname) == 0){       
                pthread_mutex_unlock(&client_mutex);
                snprintf(notice , sizeof(notice) , "ERROR Cannot pair with yourself.");
                if (safe_send_msg(connfd , notice , strlen(notice)) < 0){
                    break;
                }
                //pthread_mutex_unlock(&client_mutex);
                continue;
            }
            int target_idx = -1;
            for (int i = 0 ; i < MAX_CLIENT ; i++){
                if (client[i].active == 1 && strcmp(client[i].nickname , target_n) == 0){
                    target_idx = i;
                    break;
                }
            }
            if (target_idx == -1){
                pthread_mutex_unlock(&client_mutex);
                snprintf(notice , sizeof(notice) , "ERROR User not found");
                if (safe_send_msg(connfd , notice , strlen(notice)) < 0){
                    break;
                }
                continue;
            }
            else{
                if (client[target_idx].partner_fd == -1 && client[target_idx].pending_from_fd == -1){
                    client[target_idx].pending_from_fd = connfd;
                    int target_fd = client[target_idx].fd;      //I cant write it inside safe_send_msg cause its global , so i store it before unlock
                    
                    pthread_mutex_unlock(&client_mutex);

                    char rep_confd[128];
                    char rep_sedfd[128];
                    
                    snprintf(rep_confd , sizeof(rep_confd) , "REPLY Invite sent to %s" , target_n);     //target_n is better than client[target].nick , because client is global so after unlock it can be change
                    snprintf(rep_sedfd , sizeof(rep_sedfd) , "REPLY %s wants to chat ! Type /accept or /reject" , me->nickname);
                    
                    if (safe_send_msg(connfd , rep_confd , strlen(rep_confd)) < 0){
                        perror("ERROR in invite");
                        break;
                    }
                    safe_send_msg(target_fd , rep_sedfd , strlen(rep_sedfd));
                }
                else{

                    pthread_mutex_unlock(&client_mutex);
                    
                    snprintf(notice , sizeof(notice) , "ERROR User is busy or has a pending invite.");
                    if (safe_send_msg(connfd , notice , strlen(notice)) < 0){
                        break;
                    }
                    continue;
                }
            }
            continue;
        }

        else if (strcmp(msg , "/accept") == 0){
            pthread_mutex_lock(&client_mutex);
            if (me->pending_from_fd == -1){
                pthread_mutex_unlock(&client_mutex);
                snprintf(notice , sizeof(notice) , "ERROR No pending invite.");
                if (safe_send_msg(connfd , notice , strlen(notice)) < 0){
                    break;
                }
                continue;
            }
            
            int sender_fd = me->pending_from_fd;
            me->pending_from_fd = -1;
            int sender_idx = -1;

            for (int i = 0 ; i < MAX_CLIENT ; i++){
                if (client[i].fd == sender_fd && client[i].active == 1){
                    sender_idx = i;
                    break;
                }
            }
            if (sender_idx == -1 || client[sender_idx].partner_fd != -1 || me->partner_fd != -1){       //in case paired with some one else 
                pthread_mutex_unlock(&client_mutex);
                snprintf(notice , sizeof(notice) , "ERROR User is no longer available.");
                if (safe_send_msg(connfd , notice , strlen(notice)) < 0){
                    break;
                }
                continue;
            }
            client_t *sender = &client[sender_idx];
            me->mode = MODE_HUMAN;
            sender->mode = MODE_HUMAN;
            me->partner_fd = sender_fd;
            sender->partner_fd = connfd;
            char sender_nick[64];
            snprintf(sender_nick, sizeof(sender_nick), "%s", sender->nickname);

            pthread_mutex_unlock(&client_mutex);
            
            snprintf(notice , sizeof(notice) , "REPLY Paired with %s Start chatting" , sender_nick);
            char sender_notice[128];
            snprintf(sender_notice , sizeof(sender_notice) , "REPLY %s accepted! Start chatting" , me->nickname);

            if (safe_send_msg(connfd , notice , strlen(notice)) < 0){
                perror("ERROR in start chatting ");
                break;
            }
            safe_send_msg(sender_fd , sender_notice , strlen(sender_notice));
            continue;
        }

        else if (strcmp(msg , "/reject") == 0){
            pthread_mutex_lock(&client_mutex);
            if (me->pending_from_fd == -1){
                pthread_mutex_unlock(&client_mutex);
                if (safe_send_msg(connfd , "ERROR No pending invite" , 23) < 0){
                    break;
                }
                continue;
            }

            int sender_fd = me->pending_from_fd;
            me->pending_from_fd = -1;
            int sender_idx = -1;

            for (int i = 0 ; i < MAX_CLIENT ; i++){
                if (client[i].fd == sender_fd && client[i].active == 1){
                    sender_idx = i;
                    break;
                }
            }
            int still_on;
            if (sender_idx != -1){
                still_on = 1;
            }
            else {
                still_on = 0;
            }
            
            pthread_mutex_unlock(&client_mutex);
            
            //char re_clnt[128];
            //snprintf(re_clnt , sizeof(re_clnt) , "REPLY Invite rejected");
            if (safe_send_msg(connfd , "REPLY Invite rejected" , 21) < 0){
                perror("ERROR in notice client");
                break;
            }
            if (still_on){
                snprintf(notice , sizeof(notice) , "REPLY %s rejected your invite" , me->nickname);
                safe_send_msg(sender_fd , notice , strlen(notice));
            }
            continue;
        }

        else if (strncmp(msg , "/llm " , 5) == 0){
            char * question = msg + 5;
            if (question[0] == '\0'){
                if (safe_send_msg(connfd , "ERROR /llm <empty>" , 18) < 0){
                    perror("ERROR in /llm <empty>");
                    break;
                }
                continue;
            }

            llm_reply(question , replay , sizeof(replay));

            if (replay[0] == '\0'){
                snprintf(replay , sizeof(replay) , "(no output)");
            }

            char out[MAX_MSG + 1];  
            snprintf(out , sizeof(out) , "REPLY %.*s" , MAX_MSG - 6 , replay); 
            if (safe_send_msg(connfd , out , strlen(out)) < 0){
                perror("REPLAY TO CLIENT");
                break;
            }
            continue;
        }

        else if (strcmp(msg , "/llm") == 0){
            if (safe_send_msg(connfd , "ERROR Usage: /llm <question>" , 28) < 0){
                break;
            }
            continue;
        }

        else if (msg[0] == '/') {
            snprintf(notice, sizeof(notice), "ERROR Unknown command.");
            if (safe_send_msg(connfd, notice, strlen(notice)) < 0) {
                break;
            }
            continue;
        }

        pthread_mutex_lock(&client_mutex);
        int cur_mode = me->mode;
        int pfd = me->partner_fd;
        pthread_mutex_unlock(&client_mutex);

        if (cur_mode == MODE_BOT){
            if (msg[0] != '!'){
                bot_reply(msg , replay , sizeof(replay)); 
            }
            else{
                run_cmd(msg+1 , replay , sizeof(replay)); 
            }
            if (replay[0] == '\0'){
                snprintf(replay , sizeof(replay) , "(no output)");
            }
            write_log(me->nickname, msg, replay);

            char out[MAX_MSG + 1];  
            snprintf(out , sizeof(out) , "REPLY %.*s" , MAX_MSG - 6 , replay); 
            if (safe_send_msg(connfd , out , strlen(out)) < 0){
                perror("REPLAY TO CLIENT");
                break;
            }
            continue;
        }
        else if (cur_mode == MODE_HUMAN){
            if (pfd == -1){
                snprintf(notice , sizeof(notice) , "ERROR Not paired yet. Use /pair <user>");
                if (safe_send_msg(connfd , notice , strlen(notice)) < 0){
                    perror("NOT paired yet");
                    break;
                }
                continue;
            }
            else {
                char out[MAX_MSG + 1];
                snprintf(out , sizeof(out) , "[%s]: %.*s" , me->nickname , MAX_MSG - 70 , msg);
                
                write_log(me->nickname, "HUMAN", msg);

                if (safe_send_msg(pfd , out , strlen(out)) < 0){
                    if (safe_send_msg(connfd , "ERROR Partner disconnected" , 26) < 0){
                        perror("ERROR in partner gone");
                        break;
                    }
                }
            }
        }
    }

    pthread_mutex_lock(&client_mutex);
    int old_pfd = me->partner_fd;
    if (old_pfd != -1){
        for (int i = 0 ; i < MAX_CLIENT ; i++){
            if (client[i].active == 1 && client[i].fd == old_pfd){
                client[i].partner_fd = -1;
                client[i].mode = MODE_BOT;
                break;
            }
        }
    }
    for (int i = 0 ; i < MAX_CLIENT ; i++){
        if (client[i].active == 1 && client[i].pending_from_fd == connfd){
            client[i].pending_from_fd = -1;
        }
    }

    me->active = 0;
    me->fd = -1;
    me->partner_fd = -1;
    me->pending_from_fd = -1;
    char s_nick[64];
    snprintf(s_nick, sizeof(s_nick), "%s", me->nickname);

    pthread_mutex_unlock(&client_mutex);

    if (old_pfd != -1){
        char bye[128];
        snprintf (bye , sizeof(bye) , "ERROR %s disconnected. You are back in BOT mode." , s_nick);
        safe_send_msg(old_pfd , bye , strlen(bye));
    }

    printf("Client %s disconnected.\n", s_nick);
    write_log(s_nick, "DISCONNECT", "disconnected");
    close(connfd);
    return NULL;
}


int main(int argc , char ** argv){
    int listenfd;
    int connfd;
    int port;
    socklen_t clientlen;
    struct sockaddr_in serveraddr;
    //char nickname[64];     
    //char buffer[MAX_MSG + 1];
    //char replay[MAX_MSG + 1];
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
    curl_global_init(CURL_GLOBAL_DEFAULT);

    while(1){
        clientlen = sizeof(serveraddr);
        if ((connfd = accept(listenfd , (SA*)&serveraddr , &clientlen)) < 0 ){
            perror("accept");
            continue;   
        }
        int slot = -1;
        pthread_mutex_lock(&client_mutex);

        for (int i = 0 ; i < MAX_CLIENT ; i++){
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
            safe_send_msg(connfd , "ERROR server full" , 17);
            close (connfd);
            continue;
        }
        else {      // this part extra safety maybe thread doesnot create 
            if (pthread_create(&tid , NULL , handle_client , &client[slot]) != 0){
                perror("pthread_create");
                pthread_mutex_lock(&client_mutex);
                client[slot].active = 0;
                client[slot].fd = -1;
                pthread_mutex_unlock(&client_mutex);
                close(connfd);
            } else {
                pthread_detach(tid);    //// to remove tid from memory after finish
            }

        }
    }
    return 0;

}