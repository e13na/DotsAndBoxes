// net.c
// the sockets and the listening thread for sprint 3 (see net.h)

#define _DEFAULT_SOURCE      // linux: turns on the socket and ifaddrs stuff with -std=c99
#define _DARWIN_C_SOURCE     // same thing for the mac
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <poll.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <ifaddrs.h>
#include "net.h"

int net_listen(int port)
{
    int fd, yes = 1;
    struct sockaddr_in addr;

    fd = socket(AF_INET, SOCK_STREAM, 0);   // a tcp socket
    if (fd < 0)
        return -1;

    // lets us reuse the port right away if we restart the game
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));

    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);   // accept on any of our ip addresses
    addr.sin_port = htons(port);                // htons = put the port in network byte order

    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0 || listen(fd, 1) < 0) {
        close(fd);
        return -1;
    }
    return fd;
}

int net_accept(int listen_fd, int timeout_ms)
{
    struct pollfd p;
    p.fd = listen_fd;
    p.events = POLLIN;

    // poll waits until someone is knocking, or the time runs out.
    // this way the screen doesnt freeze and q still works while we wait
    if (poll(&p, 1, timeout_ms) <= 0)
        return -1;
    return accept(listen_fd, NULL, NULL);
}

int net_connect_start(const char *ip, int port)
{
    int fd;
    struct sockaddr_in addr;

    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    if (inet_pton(AF_INET, ip, &addr.sin_addr) != 1)   // turns "192.168.64.1" into numbers
        return -1;

    fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0)
        return -1;

    // a normal connect can block for more than a minute if the ip is wrong,
    // and then the player is stuck. so we make the socket non-blocking:
    // connect returns right away and we check on it with poll
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0 && errno != EINPROGRESS) {
        close(fd);
        return -1;
    }
    return fd;
}

int net_connect_wait(int fd, int timeout_ms)
{
    struct pollfd p;
    int err = 0;
    socklen_t len = sizeof(err);

    p.fd = fd;
    p.events = POLLOUT;   // the socket becomes writable when connect is done
    if (poll(&p, 1, timeout_ms) == 0)
        return 0;         // not yet

    // connect finished, but did it work? SO_ERROR tells us
    if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len) < 0 || err != 0)
        return -1;

    // connected, put the socket back to normal (blocking) for recv and send
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) & ~O_NONBLOCK);
    return 1;
}

void net_my_ip(char *buf, int size)
{
    struct ifaddrs *list, *it;
    char one[INET_ADDRSTRLEN];
    int used = 0;

    buf[0] = '\0';
    if (getifaddrs(&list) != 0) {
        snprintf(buf, size, "unknown");
        return;
    }

    // we go over all the network cards and list every real ipv4 address
    // (skipping 127.0.0.1, which only means "this computer"). a mac can
    // have a few, the one starting with 192.168.64 is the one the vms see
    for (it = list; it != NULL; it = it->ifa_next) {
        if (it->ifa_addr == NULL || it->ifa_addr->sa_family != AF_INET)
            continue;
        struct sockaddr_in *a = (struct sockaddr_in *)it->ifa_addr;
        if (ntohl(a->sin_addr.s_addr) == INADDR_LOOPBACK)
            continue;
        inet_ntop(AF_INET, &a->sin_addr, one, sizeof(one));
        used += snprintf(buf + used, size - used, "%s%s", used ? "  " : "", one);
        if (used >= size - 1)
            break;
    }
    freeifaddrs(list);
    if (buf[0] == '\0')
        snprintf(buf, size, "unknown");
}

// this is the second thread. it only reads from the socket, and every
// time a full line arrives it turns it into a Move and adds it to the queue
static void *listen_thread(void *arg)
{
    NetLink *n = (NetLink *)arg;
    char line[64];
    int len = 0;
    char ch;
    Move m;

    while (recv(n->fd, &ch, 1, 0) == 1) {   // one byte at a time, simple and good enough
        if (ch != '\n') {
            if (len < (int)sizeof(line) - 1)
                line[len++] = ch;
            continue;
        }
        line[len] = '\0';
        len = 0;

        if (sscanf(line, "MOVE %d %d %d %d", &m.r1, &m.c1, &m.r2, &m.c2) == 4) {
            // the main thread might be reading the queue right now,
            // so we lock before touching it and unlock right after
            pthread_mutex_lock(&n->lock);
            if ((n->tail + 1) % NET_QUEUE != n->head) {   // only if the queue isnt full
                n->queue[n->tail] = m;
                n->tail = (n->tail + 1) % NET_QUEUE;
            }
            pthread_mutex_unlock(&n->lock);
        }
    }

    // recv gave 0 or an error: the other player closed the game
    pthread_mutex_lock(&n->lock);
    n->closed = 1;
    pthread_mutex_unlock(&n->lock);
    return NULL;
}

int net_start(NetLink *n, int fd)
{
    // if the other side closes and we still send, the os would kill our
    // program with SIGPIPE. we ignore it and just get an error instead
    signal(SIGPIPE, SIG_IGN);

    n->fd = fd;
    n->head = n->tail = 0;
    n->closed = 0;
    pthread_mutex_init(&n->lock, NULL);
    if (pthread_create(&n->thread, NULL, listen_thread, n) != 0) {
        pthread_mutex_destroy(&n->lock);
        return -1;
    }
    return 0;
}

int net_send_move(NetLink *n, const Move *m)
{
    char line[64];
    int len = snprintf(line, sizeof(line), "MOVE %d %d %d %d\n", m->r1, m->c1, m->r2, m->c2);
    return send(n->fd, line, len, 0) == len ? 0 : -1;
}

int net_poll_move(NetLink *n, Move *out)
{
    int result = 0;

    pthread_mutex_lock(&n->lock);
    if (n->head != n->tail) {            // theres a move waiting
        *out = n->queue[n->head];
        n->head = (n->head + 1) % NET_QUEUE;
        result = 1;
    } else if (n->closed) {
        result = -1;
    }
    pthread_mutex_unlock(&n->lock);
    return result;
}

void net_stop(NetLink *n)
{
    shutdown(n->fd, SHUT_RDWR);        // wakes up the thread if its stuck in recv
    pthread_join(n->thread, NULL);     // wait for it to finish
    close(n->fd);
    pthread_mutex_destroy(&n->lock);
}