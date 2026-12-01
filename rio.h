#ifndef RIO_H
#define RIO_H

#include <sys/types.h>

#define RIO_BUFSIZE 8192

typedef struct {
    int    rio_fd;                 //for socket and pipes
    ssize_t rio_cnt;               //for unread parts
    char  *rio_bufptr;             //point at the first bit that we didn't read
    char   rio_buf[RIO_BUFSIZE];   //buffer
} rio_t;

// Unbuffered
ssize_t rio_readn(int fd, void *usrbuf, size_t n);
ssize_t rio_writen(int fd, const void *usrbuf, size_t n);

// Buffered
void    rio_readinitb(rio_t *rp, int fd);
ssize_t rio_readlineb(rio_t *rp, void *usrbuf, size_t maxlen);
ssize_t rio_readnb(rio_t *rp, void *usrbuf, size_t n);

#define MAX_MSG 4096

//Send
int send_msg(int fd, const char *payload, size_t len);
//Receive
ssize_t recv_msg(int fd, char *buf, size_t bufsize);

#endif
