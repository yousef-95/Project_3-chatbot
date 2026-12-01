#include <errno.h>
#include <string.h>
#include <unistd.h>
#include <stdint.h>
#include <arpa/inet.h>
#include "rio.h"


ssize_t rio_readn(int fd, void *usrbuf, size_t n)
{
    size_t nleft = n;		//Bytes left
    ssize_t nread;		//saving the reading bytes
    char *bufp = usrbuf;	//point at the last byte

    //keep trying untile nleft = 0
    while (nleft > 0) {
        if ((nread = read(fd, bufp, nleft)) < 0) {
            if (errno == EINTR) nread = 0;   
            else return -1;
        } else if (nread == 0) {
            break;                            //EOF
        }
        nleft -= nread;
        bufp  += nread;
    }
    return (ssize_t)(n - nleft);
}


ssize_t rio_writen(int fd, const void *usrbuf, size_t n)
{
    size_t nleft = n;
    ssize_t nwritten;
    const char *bufp = usrbuf;

    while (nleft > 0) {
        if ((nwritten = write(fd, bufp, nleft)) <= 0) {
            if (errno == EINTR) nwritten = 0;             
	    else return -1;
        }
        nleft -= nwritten;
        bufp  += nwritten;
    }
    return (ssize_t)n;
}

//making sure the struct is ready to be used
void rio_readinitb(rio_t *rp, int fd)
{
    rp->rio_fd = fd;
    rp->rio_cnt = 0;
    rp->rio_bufptr = rp->rio_buf;
}

//refill the struct (this function only used inside rio_readlineb & rio_readnb)
static ssize_t rio_read(rio_t *rp, char *usrbuf, size_t n)
{
    while (rp->rio_cnt <= 0) {
        rp->rio_cnt = read(rp->rio_fd, rp->rio_buf, sizeof(rp->rio_buf));
        if (rp->rio_cnt < 0) {
            if (errno != EINTR) return -1;
        } else if (rp->rio_cnt == 0) {
            return 0;                         //EOF
        } else {
            rp->rio_bufptr = rp->rio_buf;
        }
    }
    size_t cnt = n;
    if ((size_t)rp->rio_cnt < n) cnt = (size_t)rp->rio_cnt;
    memcpy(usrbuf, rp->rio_bufptr, cnt);
    rp->rio_bufptr += cnt;
    rp->rio_cnt    -= cnt;
    return (ssize_t)cnt;
}

//For reading lines
ssize_t rio_readlineb(rio_t *rp, void *usrbuf, size_t maxlen)
{
    size_t n;
    ssize_t rc;
    char c, *bufp = usrbuf;

    for (n = 1; n < maxlen; n++) {
        if ((rc = rio_read(rp, &c, 1)) == 1) {
            *bufp++ = c;
            if (c == '\n') { n++; break; }
        } else if (rc == 0) {
            if (n == 1) return 0;             
            break;                            
        } else {
            return -1;
        }
    }
    *bufp = '\0';
    return (ssize_t)(n - 1);
}

ssize_t rio_readnb(rio_t *rp, void *usrbuf, size_t n)
{
    size_t nleft = n;
    ssize_t nread;
    char *bufp = usrbuf;

    while (nleft > 0) {
        if ((nread = rio_read(rp, bufp, nleft)) < 0) return -1;
        else if (nread == 0) break;
        nleft -= nread;
        bufp  += nread;
    }
    return (ssize_t)(n - nleft);
}

//send & recive

int send_msg(int fd, const char *payload, size_t len)
{
    if (len > MAX_MSG) return -1;
    uint32_t netlen = htonl((uint32_t)len);           //host -> network order
    if (rio_writen(fd, &netlen, sizeof(netlen)) != (ssize_t)sizeof(netlen))
        return -1;
    if (len > 0 && rio_writen(fd, payload, len) != (ssize_t)len)
        return -1;
    return 0;
}

ssize_t recv_msg(int fd, char *buf, size_t bufsize)
{
    uint32_t netlen;
    ssize_t n = rio_readn(fd, &netlen, sizeof(netlen));
    if (n == 0) return 0;                              
    if (n != (ssize_t)sizeof(netlen)) return -1;       

    uint32_t len = ntohl(netlen);                      
    if (len > MAX_MSG || len >= bufsize) return -1;

    if (len > 0 && rio_readn(fd, buf, len) != (ssize_t)len)
        return -1;                                     
    buf[len] = '\0';
    return (ssize_t)len;
}
