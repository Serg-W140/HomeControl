#define _POSIX_C_SOURCE 199309L
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <pthread.h>
#include <unistd.h>
#include <time.h>
#include <errno.h>

#include "home.h"

#define RED "\033[0;31m"
#define RESET "\033[0m"

static int global_id_counter = 0;

void togglePower(Device *d) {
    d->status ^= PWR_BIT;
}

void checkDevice(HomeSystem *s, Device *d, void(*onAlert)(HomeSystem *, Device *)) {
    if(d->status & ERR_BIT) onAlert(s,d);
}

void initSystemLog(SystemLog *a) {
    a->head = 0;
    a->count = 0;
}

void addLog(SystemLog *l, int id, const char *msg) {
    strncpy(l->entries[l->head].message, msg, sizeof(l->entries->message) - 1);
    l->entries[l->head].message[sizeof(l->entries->message) - 1] = '\0';
    l->entries[l->head].deviceID = id;
    l->head++;
    if(l->head == MAX_LOG) l->head = 0;
    if (l->count < MAX_LOG) l->count++; 
}

void initHomeSystem(HomeSystem *a) {
    strncpy(a->password, "1234", sizeof(a->password) - 1);
    a->size = 0;
    a->capacity = 5;
    a->devices = malloc(a->capacity * sizeof(Device));
    if(a->devices == NULL) {
        a->capacity = 0;
        return;
    }
    pthread_mutex_init(&a->lock, NULL);
    pthread_cond_init(&a->cond, NULL);

    a->event_flag = 0;
    a->running = 1;

    a->q_head = 0;
    a->q_tail = 0;
    a->q_count = 0;

    initSystemLog(&a->log);
}

void registerDevice(HomeSystem *sys, Device d){
    pthread_mutex_lock(&sys->lock);
    if(sys->size == sys->capacity) {
        int new_capacity = (sys->capacity == 0) ? 5 : sys->capacity * 2;
        
        Device *temp = realloc(sys->devices, new_capacity * sizeof(Device));
        if(temp == NULL) {
            printf("Error: realloc failed\n");
            return;
        }
        sys->devices = temp;
        sys->capacity = new_capacity;
    }
    sys->devices[sys->size] = d;
    sys->size++;
    pthread_mutex_unlock(&sys->lock);
    printf("Device [%d] registered\n", d.id);
}

void showStatus(HomeSystem *sys) {
    printf("\n --- HOME SYSTEM STATUS ---\n");
    for(int i = 0; i < sys->size; i++) {
        Device *d = &sys->devices[i];

        printf("Device [%d] %s: ", sys->devices[i].id,  sys->devices[i].name);

        if(d->status & PWR_BIT) printf("\"ON\" ");
        else printf("\"OFF\" ");

        if(d->status & ERR_BIT) printf(RED "!!! ERROR !!!" RESET); 

        switch(d->type) {
            case TYPE_LIGHT: 
                printf(" | Brightness: %d%%", d->data.light.level);
                break;
            case TYPE_THERMOSTAT: 
                printf(" | Temp: %.1f°C / Target: %.1f°C", d->data.thermo.current_temp, d->data.thermo.target_temp);
                break;
            case TYPE_LOCK: 
                printf(" | Status: %s", d->data.lock.is_locked ? "LOCKED" : "UNLOCKED");
                break;
        }

        printf("\n"); 
    }
}

int fuction_id() {
   return global_id_counter++;
}

void set_id_counter(int val) {
    global_id_counter = val;
}

Device *findDevice(HomeSystem *sys, int id) {
    for(int i = 0; i < sys->size; i++) {
        if(sys->devices[i].id == id) {
            return &sys->devices[i];
        }
    }
    return NULL;
}

void repairRoutine(HomeSystem *sys, Device *d) {
    // pthread_mutex_lock(&sys->lock);
    printf(" --- System: Repairing device [%d] %s...\n", d->id, d->name);
    d->status &= ~ERR_BIT;
    // pthread_mutex_unlock(&sys->lock);
}

void *backgroundMonitor(void *arg) {
    HomeSystem *sys = (HomeSystem*)arg;
    struct timespec ts;

    while(1) {
        pthread_mutex_lock(&sys->lock);

        clock_gettime(CLOCK_REALTIME, &ts);
        ts.tv_sec += 2;

        while(sys->running && sys->q_count == 0) {
            int res = pthread_cond_timedwait(&sys->cond, &sys->lock, &ts);
            if(res == ETIMEDOUT) break;
        }

        if(!sys->running && sys->q_count == 0) {
            pthread_mutex_unlock(&sys->lock);
            break;
        }
        
        if(sys->q_count > 0) {
            Command cmd = sys->queue[sys->q_head];
        
            sys->q_head = (sys->q_head + 1) % CMD_QUEUE_SIZE;
            sys->q_count--;
        
            switch(cmd.type) {
                case CMD_REPAIR_DEVICE: {
                    Device *d = findDevice(sys, cmd.deviceID);
                    if(d) repairRoutine(sys, d);
                    break;
                }
                case CMD_INFO_DUMP:
                showStatus(sys);
                break;
                
                default: break;
            }
        }
        
        for (int i = 0; i < sys->size; i++) {
            if(sys->devices[i].update != NULL) {
                sys->devices[i].update(sys, &sys->devices[i]);
            }
        }

        pthread_mutex_unlock(&sys->lock);
    }
    return NULL;
}

void sendCommand(HomeSystem *sys, CmdType type, int devId) {
    pthread_mutex_lock(&sys->lock);

    if(sys->q_count < CMD_QUEUE_SIZE) {
        sys->queue[sys->q_tail].type = type;
        sys->queue[sys->q_tail].deviceID = devId;
        sys->q_tail = (sys->q_tail + 1) % CMD_QUEUE_SIZE;
        sys->q_count++;

        pthread_cond_signal(&sys->cond);
    } else {
        printf("[System] Error: Command queue full!\n");
    }
    pthread_mutex_unlock(&sys->lock);

}

void saveSystem(HomeSystem *sys, const char *filename) {
    pthread_mutex_lock(&sys->lock);
    
    FILE *f = fopen(filename, "wb");
    if(!f) {
        perror("Failed to open file for saving");
        pthread_mutex_unlock(&sys->lock);
        return;
    }

    fwrite(&sys->size, sizeof(int), 1, f);
    fwrite(sys->devices, sizeof(Device), sys->size, f);

    fclose(f);
    pthread_mutex_unlock(&sys->lock);
    // printf("[System] Data saved to %s\n", filename);
}

void loadSystem(HomeSystem *sys, const char *filename) {
    FILE *f = fopen(filename, "rb");
    if(!f) {
        printf("[System] No save file found. Starting fresh.\n");
        return;
    }

    int loaded_size;
    fread(&loaded_size, sizeof(int), 1, f);

    pthread_mutex_lock(&sys->lock);

    Device *temp = realloc(sys->devices, loaded_size * sizeof(Device));
    if(temp) {
        sys->devices = temp;
        sys->size = loaded_size;
        sys->capacity = loaded_size;
        fread(sys->devices, sizeof(Device), sys->size, f);
        for(int i = 0; i < sys->size;  i++) {
            assignBehavior(&sys->devices[i]);
        }
        printf("[System] %d devices restored from %s and behaviors assigned.\n", sys->size, filename);
        int last_id = sys->devices[sys->size - 1].id;
        set_id_counter(last_id + 1);
    }

    fclose(f);
    pthread_mutex_unlock(&sys->lock);
}

void *loggerTread(void *arg) {
    HomeSystem *sys = (HomeSystem*)(arg);
    struct timespec ts;

    while(10) {
        pthread_mutex_lock(&sys->lock);

        clock_gettime(CLOCK_REALTIME, &ts);
        ts.tv_sec += 10;

        pthread_cond_timedwait(&sys->cond, &sys->lock, &ts);

        if(!sys->running) {
            pthread_mutex_unlock(&sys->lock);
            break;
        }

        pthread_mutex_unlock(&sys->lock);
           
        saveSystem(sys, "data.bin");
        // printf("[Logger] Autocave complete.\n");
    }
    // printf("[Logger] Thread exiting...\n");
    saveSystem(sys, "data.bin");
    return NULL;
}

void behavior_thermo(HomeSystem *sys, Device *d) {
    if(!(d->status & PWR_BIT)) return;
    
    if (d->data.thermo.current_temp < d->data.thermo.target_temp) {
        d->data.thermo.current_temp+=0.2f;
    }
     
    if(d->data.thermo.current_temp > 45.0f) {
        d->status |= ERR_BIT;
        addLog(&sys->log, d->id, "CRITICAL: Thermo Overheat!");
    }
}

void behavior_light(HomeSystem *sys, Device *d) {
    if(!(d->status & PWR_BIT)) return;

    if(rand() % 10 == 0) {
        addLog(&sys->log, d->id, "Ligth flickered...");
    }

    if(rand() % 1000 == 0) {
        d->status |= ERR_BIT;
        addLog(&sys->log, d->id, "Light bulb burned out!");
    }
}

void behavior_lock(HomeSystem *sys, Device *d) {
    if(rand() % 500 == 0) {
        d->status |= ERR_BIT;
        addLog(&sys->log, d->id, "Lock mechanism jammed!");
    }
}

void assignBehavior(Device *d) {
    switch(d->type) {
        case TYPE_THERMOSTAT: d->update = behavior_thermo; break;
        case TYPE_LIGHT: d->update = behavior_light; break;
        case TYPE_LOCK: d->update = behavior_lock; break;
        default: d->update = NULL; break;
    }
}