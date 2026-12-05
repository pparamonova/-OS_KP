#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include "common.h"

void send_message(int fd, int type, const char *from, const char *to, const char *text) {
    Message m;
    memset(&m, 0, sizeof(m));
    m.type = type;
    strncpy(m.from, from, 31);
    strncpy(m.to, to, 31);
    strncpy(m.text, text, 255);
    write(fd, &m, sizeof(m));
}

void print_help() {
    printf("/msg <login> <text>   - private message\n");
    printf("/create <group>       - create group\n");
    printf("/join <group>         - join group\n");
    printf("/gmsg <group> <text>  - message to group\n");
    printf("/help                 - show commands\n");
    printf("/exit                 - quit\n\n");
}

void receive_loop(const char *path) {
    int fd = open(path, O_RDONLY);
    if (fd < 0) {
        exit(1);
    }
    Message m;
    while (read(fd, &m, sizeof(m)) == sizeof(m)) {
        if (m.type == PRIVATE) {
            printf("\n[%s]: %s\n", m.from, m.text);
        } else if (m.type == GROUP_MSG) {
            printf("\n[%s] %s: %s\n", m.to, m.from, m.text);
        } else if (m.type == INFO) {
            printf("\n* %s\n", m.text);
        } else if (m.type == DENIED) {
            printf("\n* %s\n", m.text);
            unlink(path);
            kill(getppid(), SIGTERM);
            exit(0);
        }
        fflush(stdout);
    }
    exit(0);
}

int main() {
    char login[32];
    printf("Login: ");
    if (fgets(login, sizeof(login), stdin) == NULL) {
        return 1;
    }
    login[strcspn(login, "\n")] = '\0';
    if (strlen(login) == 0) {
        printf("Empty login\n");
        return 1;
    }

    char path[64];
    snprintf(path, sizeof(path), "/tmp/chat_%d", getpid());
    mkfifo(path, 0666);

    int server_fd = open(SERVER_FIFO, O_WRONLY);
    if (server_fd < 0) {
        perror("Server is not running");
        unlink(path);
        return 1;
    }

    send_message(server_fd, LOGIN, login, "", path);

    pid_t pid = fork();
    if (pid == 0) {
        receive_loop(path);
    }

    sleep(1);

    int status;
    if (waitpid(pid, &status, WNOHANG) != 0) {
        printf("Connection failed. Try another login.\n");
        unlink(path);
        close(server_fd);
        return 1;
    }

    print_help();
    
    char line[512];
    while (fgets(line, sizeof(line), stdin) != NULL) {
        char target[32];
        char text[256];
        if (strncmp(line, "/exit", 5) == 0) {
            break;
        } else if (strncmp(line, "/help", 5) == 0) {
            print_help();
        } else if (sscanf(line, "/msg %31s %255[^\n]", target, text) == 2) {
            send_message(server_fd, PRIVATE, login, target, text);
        } else if (sscanf(line, "/gmsg %31s %255[^\n]", target, text) == 2) {
            send_message(server_fd, GROUP_MSG, login, target, text);
        } else if (sscanf(line, "/create %31s", target) == 1) {
            send_message(server_fd, CREATE_GROUP, login, target, "");
        } else if (sscanf(line, "/join %31s", target) == 1) {
            send_message(server_fd, JOIN_GROUP, login, target, "");
        } else {
            printf("Unknown command, type /help\n");
        }
    }

    send_message(server_fd, LOGOUT, login, "", "");
    kill(pid, SIGTERM);
    waitpid(pid, NULL, 0);
    unlink(path);
    close(server_fd);
    return 0;
}