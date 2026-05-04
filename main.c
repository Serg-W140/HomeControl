#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <pthread.h>
#include <unistd.h>
#include <signal.h>
#include <time.h>
#include <ncurses.h>
#include <arpa/inet.h>

#include  "home.h"

volatile sig_atomic_t graceful_quit = 0;

void handle_sigint(int sig) {
    (void)sig;
    graceful_quit = 1;
}

int main() {
    signal(SIGINT, handle_sigint);
    srand(time(NULL));

    HomeSystem my_system;
    initHomeSystem(&my_system);
    loadSystem(&my_system, "data.bin");
    
    // Device *t = findDevice(&my_system, 1);
    // if(t) t->status &= ~ERR_BIT;
    
    // my_system.devices[0].status |= PWR_BIT;
    
    pthread_t threadId;
    pthread_create(&threadId, NULL, backgroundMonitor, &my_system);

    pthread_t threadLog;
    pthread_create(&threadLog, NULL, loggerTread, &my_system);

    pthread_t threadNet;
    if(pthread_create(&threadNet, NULL, networkThread, &my_system) != 0) {
        perror("Failed to create network thread");
    }
    
    initscr();
    start_color();
    init_pair(1, COLOR_CYAN, COLOR_BLACK);
    init_pair(2, COLOR_RED, COLOR_BLACK);
    noecho();
    curs_set(0);
    timeout(100);

    // pthread_mutex_lock(&my_system.lock);
    // my_system.devices[1].status |= ERR_BIT;
    // pthread_mutex_unlock(&my_system.lock);
    // sendCommand(&my_system, CMD_REPAIR_DEVICE, 1);
    // sendCommand(&my_system, CMD_INFO_DUMP, 1);
   
    State currentState = MENU;
    // int choice;


    while(currentState != EXIT && !graceful_quit) {

        erase();

        attron(A_BOLD | COLOR_PAIR(1));
        mvprintw(1, 2, "--- HOMECONTROL DASHBOARD ---");
        attroff(A_BOLD | COLOR_PAIR(1));
        mvprintw(2, 2, "[Q; Exit | R: Repair All | T: Toggle ID: 0 | P: Set Temp]");

        pthread_mutex_lock(&my_system.lock);
        for(int i = 0; i < my_system.size; i++) {
            Device *d = &my_system.devices[i];

            if(d->status & ERR_BIT) attron(COLOR_PAIR(2) | A_REVERSE);

            mvprintw(4 + i, 2, "ID:%-2d | %-15s | [%-3s]", d->id, d->name, (d->status & PWR_BIT) ? "ON" : "OFF");

            if(d->type == TYPE_THERMOSTAT) {
                printw(" | Temp: %4.1f C", d->data.thermo.current_temp);
            }
            attroff(COLOR_PAIR(2) | A_REVERSE);
        }

        mvprintw(12, 2, "--- RECENT LOGS ---");
        for(int i = 0; i < my_system.log.count; i++) {
            mvprintw(13 + i, 4, "> %s", my_system.log.entries[i].message);
        }

        pthread_mutex_unlock(&my_system.lock);

        refresh();

        int ch = getch();
        switch (ch) {
            case 'q': case 'Q': case '0':
                currentState = EXIT;
                break;

            case 'r': case 'R':
                pthread_mutex_lock(&my_system.lock);
                for(int i = 0; i < my_system.size; i++) {
                    checkDevice(&my_system, &my_system.devices[i], repairRoutine);
                }
                pthread_mutex_unlock(&my_system.lock);
                break;

            case 't': case 'T': 
                pthread_mutex_lock(&my_system.lock);
                if(my_system.size > 0) togglePower(&my_system.devices[0]);
                pthread_mutex_unlock(&my_system.lock);
                break;

            case 'p': case 'P': {
                echo();
                curs_set(1);
                mvprintw(20, 2, "Enter target temp for ID 0: ");
                float new_t;
                if(scanw("%f", &new_t) == 1) {
                    pthread_mutex_lock(&my_system.lock);
                    if(my_system.size > 0 && my_system.devices[0].type == TYPE_THERMOSTAT) {
                        my_system.devices[0].data.thermo.target_temp = new_t;
                    }
                    pthread_mutex_unlock(&my_system.lock);
                }
                noecho();
                curs_set(0);
                break;
            }
        }
            usleep(20000);
    }
        endwin();

        pthread_mutex_lock(&my_system.lock);
        my_system.running = 0;
        pthread_cond_broadcast(&my_system.cond);
        pthread_mutex_unlock(&my_system.lock);

        int sock = socket(AF_INET, SOCK_STREAM, 0);
        struct sockaddr_in serv_addr = {0};
        serv_addr.sin_family = AF_INET;
        serv_addr.sin_port = htons(8080);
        inet_pton(AF_INET, "127.0.0.1", &serv_addr.sin_addr);
        connect(sock, (struct sockaddr *)&serv_addr, sizeof(serv_addr));
        close(sock);

        pthread_join(threadId, NULL);
        pthread_join(threadLog, NULL);
        pthread_join(threadNet, NULL);

        printf("System shut down cleanly.\n");

    showStatus(&my_system);

    pthread_mutex_destroy(&my_system.lock);
    pthread_cond_destroy(&my_system.cond);

    free(my_system.devices);
    return 0;
}