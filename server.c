#include <stdio.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include "common.h"

#define MAX_USERS 100
#define MAX_GROUPS 50

typedef struct {
    char login[32];
    int fd;
    int active;
} User;

typedef struct {
    char name[32];
    int members[MAX_USERS];
    int count;
    int active;
} Group;

User users[MAX_USERS];
Group groups[MAX_GROUPS];

int find_user(const char *login) {
    for (int i = 0; i < MAX_USERS; i++) {
        if (users[i].active && strcmp(users[i].login, login) == 0) {
            return i;
        }
    }
    return -1;
}

int find_group(const char *name) {
    for (int i = 0; i < MAX_GROUPS; i++) {
        if (groups[i].active && strcmp(groups[i].name, name) == 0) {
            return i;
        }
    }
    return -1;
}

int is_member(int g, int u) {
    for (int i = 0; i < groups[g].count; i++) {
        if (groups[g].members[i] == u) {
            return 1;
        }
    }
    return 0;
}

void remove_from_groups(int u) {
    for (int g = 0; g < MAX_GROUPS; g++) {
        if (!groups[g].active) {
            continue;
        }
        for (int i = 0; i < groups[g].count; i++) {
            if (groups[g].members[i] == u) {
                groups[g].members[i] = groups[g].members[groups[g].count - 1];
                groups[g].count--;
                break;
            }
        }
    }
}

void send_to(int u, int type, const char *from, const char *to, const char *text) {
    Message m;
    memset(&m, 0, sizeof(m));
    m.type = type;
    strncpy(m.from, from, 31);
    strncpy(m.to, to, 31);
    strncpy(m.text, text, 255);

    if (write(users[u].fd, &m, sizeof(m)) != sizeof(m)) {
        printf("Client %s disconnected unexpectedly\n", users[u].login);
        users[u].active = 0;
        close(users[u].fd);
        remove_from_groups(u);
    }
}


void handle_login(Message *m) {
    if (find_user(m->from) >= 0) {
        int fd = open(m->text, O_WRONLY);
        if (fd >= 0) {
            Message r;
            memset(&r, 0, sizeof(r));
            r.type = DENIED;
            strncpy(r.text, "Login already in use", 255);
            write(fd, &r, sizeof(r));
            close(fd);
        }
        return;
    }

    for (int i = 0; i < MAX_USERS; i++) {
        if (!users[i].active) {
            users[i].fd = open(m->text, O_RDWR); 
            if (users[i].fd < 0) {
                perror("Failed to open client pipe");
                return;
            }
            strcpy(users[i].login, m->from);
            users[i].active = 1;
            
            Message welcome;
            memset(&welcome, 0, sizeof(welcome));
            welcome.type = INFO;
            strncpy(welcome.text, "You are logged in", 255);
            write(users[i].fd, &welcome, sizeof(welcome));
            
            printf("%s logged in\n", m->from);
            return;
        }
    }
    
    int fd = open(m->text, O_WRONLY);
    if (fd >= 0) {
        Message r;
        memset(&r, 0, sizeof(r));
        r.type = INFO;
        strncpy(r.text, "Server is full", 255);
        write(fd, &r, sizeof(r));
        close(fd);
    }
}

void handle_logout(Message *m) {
    int u = find_user(m->from);
    if (u < 0) {
        return;
    }
    remove_from_groups(u);
    close(users[u].fd);
    users[u].active = 0;
    printf("%s logged out\n", m->from);
}

void handle_private(Message *m) {
    int from = find_user(m->from);
    int to = find_user(m->to);
    if (from < 0) {
        return;
    }
    if (to < 0) {
        send_to(from, INFO, "server", m->from, "User not found");
        return;
    }
    send_to(to, PRIVATE, m->from, m->to, m->text);
}

void handle_create_group(Message *m) {
    int u = find_user(m->from);
    if (u < 0) {
        return;
    }
    if (find_group(m->to) >= 0) {
        send_to(u, INFO, "server", m->from, "Group already exists");
        return;
    }
    for (int g = 0; g < MAX_GROUPS; g++) {
        if (!groups[g].active) {
            strcpy(groups[g].name, m->to);
            groups[g].members[0] = u;
            groups[g].count = 1;
            groups[g].active = 1;
            send_to(u, INFO, "server", m->from, "Group created");
            return;
        }
    }
    send_to(u, INFO, "server", m->from, "Too many groups");
}

void handle_join_group(Message *m) {
    int u = find_user(m->from);
    int g = find_group(m->to);
    if (u < 0) {
        return;
    }
    if (g < 0) {
        send_to(u, INFO, "server", m->from, "Group not found");
        return;
    }
    if (is_member(g, u)) {
        send_to(u, INFO, "server", m->from, "You are already in this group");
        return;
    }
    groups[g].members[groups[g].count] = u;
    groups[g].count++;
    send_to(u, INFO, "server", m->from, "You joined the group");
}

void handle_group_msg(Message *m) {
    int u = find_user(m->from);
    int g = find_group(m->to);
    if (u < 0) {
        return;
    }
    if (g < 0) {
        send_to(u, INFO, "server", m->from, "Group not found");
        return;
    }
    if (!is_member(g, u)) {
        send_to(u, INFO, "server", m->from, "You are not in this group");
        return;
    }
    for (int i = 0; i < groups[g].count; i++) {
        int member = groups[g].members[i];
        if (member != u) {
            send_to(member, GROUP_MSG, m->from, m->to, m->text);
        }
    }
}

int main() {
    mkfifo(SERVER_FIFO, 0666);
    int fd = open(SERVER_FIFO, O_RDWR);
    if (fd < 0) {
        perror("open");
        return 1;
    }
    printf("Server started\n");

    Message m;
    while (read(fd, &m, sizeof(m)) == sizeof(m)) {
        if (m.type == LOGIN) {
            handle_login(&m);
        } else if (m.type == LOGOUT) {
            handle_logout(&m);
        } else if (m.type == PRIVATE) {
            handle_private(&m);
        } else if (m.type == CREATE_GROUP) {
            handle_create_group(&m);
        } else if (m.type == JOIN_GROUP) {
            handle_join_group(&m);
        } else if (m.type == GROUP_MSG) {
            handle_group_msg(&m);
        }
    }

    close(fd);
    unlink(SERVER_FIFO);
    return 0;
}