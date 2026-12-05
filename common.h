#ifndef COMMON_H
#define COMMON_H

#define SERVER_FIFO "/tmp/chat_server"

enum {
    LOGIN,
    DENIED,
    LOGOUT,
    PRIVATE,
    CREATE_GROUP,
    JOIN_GROUP,
    GROUP_MSG,
    INFO
};

typedef struct {
    int type;
    char from[32];
    char to[32];
    char text[256];
} Message;

#endif