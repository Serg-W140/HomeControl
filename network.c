#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <pthread.h>
#include <unistd.h>
#include <time.h>
#include <errno.h>
#include <sys/socket.h>

#include "home.h"

void *networkThread(void *arg) {
    HomeSystem *sys = (HomeSystem*)arg;
    int server_fd;
    struct sockaddr_in address;
    int opt = 1;
    int addrlen = sizeof(address);

    server_fd = socket(AF_INET, SOCK_STREAM, 0);

    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    address.sin_family = AF_INET;
    address.sin_addr.s_addr = INADDR_ANY;
    address.sin_port = htons(8080);

    if(bind(server_fd, (struct sockaddr *)&address, sizeof(address)) < 0) {
        perror("Bind failed");
        return NULL;
    }

    listen(server_fd, 5);

    // printf("[Network] Multi-client server started on port 8080...\n");
    
    while(sys->running) {
        int client_fd = accept(server_fd, (struct sockaddr *)&address, (socklen_t*)&addrlen);
        if(client_fd < 0) continue;

        ClientTask *task = malloc(sizeof(ClientTask));
        task->client_fd = client_fd;
        task->sys = sys;

        pthread_t tid;

        if(pthread_create(&tid, NULL, handleClient, task) == 0) {
            pthread_detach(tid);
        } else {
            close(client_fd);
            free(task);
        }
    }
    close(server_fd);
    return NULL;
}

void *handleClient(void *arg) {
    ClientTask *task = (ClientTask*)arg;
    HomeSystem *sys = task->sys;
    int fd = task->client_fd;

    char buffer[1024] = {0};
    int bytes_read = read(fd, buffer, sizeof(buffer) - 1);

    if(bytes_read > 0) {
        char pass_tag[16], input_pass[16], cmd_text[16];
        int dev_id = -1;
    
        int parsed = sscanf(buffer, "%s %s %s %d", pass_tag, input_pass, cmd_text, &dev_id);

        if(parsed >= 3 && strcmp(pass_tag, "PASS") == 0) {
            pthread_mutex_lock(&sys->lock);
            int auth_ok = (strcmp(input_pass, sys->password) == 0);
            pthread_mutex_unlock(&sys->lock);
            
            if(auth_ok) {
                if(strcmp(cmd_text, "STATUS") == 0) {
                char response[2024] = "=== AUTHORIZED REMOVE STATUS ===\n";
                char line[128];

                pthread_mutex_lock(&sys->lock);
                for(int i = 0; i < sys->size; i++) {
                    Device *d = &sys->devices[i];
                    snprintf(line, sizeof(line),  "ID:%d | %s | %s | Temp:%.1f\n", d->id, d->name, (d->status & PWR_BIT) ? "ON" : "OFF", (d->type == TYPE_THERMOSTAT) ? d->data.thermo.current_temp : 0.0); 
                    strncat(response, line, sizeof(response) - strlen(response) - 1);
                }
                pthread_mutex_unlock(&sys->lock);
                send(fd, response, strlen(response), 0);
            }
            else if(strcmp(cmd_text, "REPAIR") == 0 && parsed != -1) {
                sendCommand(sys, CMD_REPAIR_DEVICE, dev_id);
                send(fd, "OK: Repairing device...\n", 24, 0);
            } else if(strcmp(cmd_text, "ADD") == 0) {
                char type_str[16], name_str[20];

                if (sscanf(buffer + (strstr(buffer, "ADD") - buffer), "ADD %s %s", type_str, name_str) == 2) {
                    Device new_d = {0};
                    new_d.id = fuction_id();
                    strncpy(new_d.name, name_str, sizeof(new_d.name) - 1);

                    if(strcmp(type_str, "LIGHT") == 0) new_d.type = TYPE_LIGHT;
                    else if(strcmp(type_str, "THERMO") == 0) new_d.type = TYPE_THERMOSTAT;
                    else new_d.type = TYPE_LOCK;
                    assignBehavior(&new_d);

                    registerDevice(sys, new_d);
                    send(fd, "OK: Device registered\n", 22, 0);
                } else {
                    send(fd, "ERR: Use ADD <TYPE> <NAME>\n", 27, 0);
                }
            }
                else {
                send(fd, "ERR: Unknown command or missing ID\n", 35, 0);
            }
        } else {
            send(fd, "ERR: Access Denied! Wrong Password.\n", 36, 0);
            printf("[Security] Blocked unauthorized access attempt.\n");
        }
    } else {
        send(fd, "ERR: Format: PASS <secret> <cmd> <id>\n", 38, 0);
    }
}
    close(fd);
    free(task);
    return NULL;
}
