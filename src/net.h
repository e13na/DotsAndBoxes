// net.h
// sprint 3: playing over the network
// one game "hosts" (it waits for someone to connect) and the other one
// "joins" by typing the host's ip address. after that both sides send
// each other their moves as a line of text, like "MOVE 0 0 0 1"
//
// the multithreading part: once we are connected we start a second
// thread that only listens for the other player's moves. it puts them
// in a small queue, and the main thread (the one drawing the screen)
// takes them out. both threads touch the queue, so its protected with
// a lock (a pthread mutex)

#ifndef NET_H
#define NET_H

#include <pthread.h>
#include "bot.h"   // for the Move type

#define NET_PORT 5555   // the port we use (5000 is taken by airplay on macs)
#define NET_QUEUE 64    // how many moves can wait in the queue

typedef struct {
    int fd;                   // the connection to the other player
    pthread_t thread;         // the thread that listens for their moves
    pthread_mutex_t lock;     // protects everything below it
    Move queue[NET_QUEUE];    // moves we got but didnt play yet
    int head, tail;           // take from head, add at tail
    int closed;               // 1 when the other player left
} NetLink;

// opens the port and waits for players, gives back the listening socket or -1
int net_listen(int port);

// waits up to timeout_ms for someone to connect
// gives back their socket, or -1 if nobody came yet
int net_accept(int listen_fd, int timeout_ms);

// starts connecting to the host at this ip without waiting
// gives back the socket, or -1 if the ip is wrong or it failed right away
int net_connect_start(const char *ip, int port);

// waits up to timeout_ms for the connection started above
// gives back 1 = connected, 0 = still trying, -1 = failed
// (we wait in small steps so the player can still press q)
int net_connect_wait(int fd, int timeout_ms);

// writes our own ip address(es) in buf, so the host can tell it to the other player
void net_my_ip(char *buf, int size);

// starts the listening thread on an open connection
int net_start(NetLink *n, int fd);

// sends one of our moves to the other player, 0 if it worked
int net_send_move(NetLink *n, const Move *m);

// takes the next move the other player sent, if there is one
// gives back 1 = we got a move, 0 = nothing yet, -1 = they left
int net_poll_move(NetLink *n, Move *out);

// closes the connection, waits for the thread to finish and cleans up
void net_stop(NetLink *n);

#endif