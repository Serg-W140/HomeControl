#ifndef HOME_H
#define HOME_H

#include <signal.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#define MAX_LOG 5
#define CMD_QUEUE_SIZE 5

struct HomeSystem;
struct Device;

typedef enum {
    CMD_NONE, 
    CMD_REPAIR_DEVICE,
    CMD_INFO_DUMP,
    CMD_EXIT
} CmdType;

typedef struct {
    CmdType type;
    int deviceID;
} Command;

typedef enum {
    TYPE_LIGHT,
    TYPE_THERMOSTAT,
    TYPE_LOCK
} DeviceType;

typedef struct {
    int level;
} LightData;

typedef struct {
    float current_temp;
    float target_temp;
} ThermoData;

typedef struct {
    int is_locked;
} LockData;

typedef struct LogEntry {
    int deviceID;
    char message[32];
} LogEntry;

typedef struct SystemLog {
    LogEntry entries[5];
    int head;
    int count;
} SystemLog;
typedef void (*DeviceBehavior)(struct HomeSystem*, struct Device*);

typedef struct Device {
    int id;
    char name[20];
    unsigned char status;
    DeviceType type;
    union {
        LightData light;
        ThermoData thermo;
        LockData lock;
    } data;
    DeviceBehavior update;
} Device;
typedef struct HomeSystem {
    Device *devices;
    int size;
    int capacity;
    SystemLog log;
    pthread_mutex_t lock;
    pthread_cond_t cond;
    int event_flag;
    Command queue[CMD_QUEUE_SIZE];
    int q_head;
    int q_tail;
    int q_count;
    int running;
    char password[16];
} HomeSystem;


#define PWR_BIT 0x01
#define ERR_BIT 0x02
#define IDLE_BIT 0x04

typedef enum {
    MENU,
    REPAIR,
    SET_TEMP,
    TOGGLE_POW,
    EXIT} State;

typedef struct {
    int client_fd;
    HomeSystem *sys;
} ClientTask;


int fuction_id();
void set_id_counter(int val);

void togglePower(Device *d);
void checkDevice(HomeSystem *s, Device *d, void(*onAlert)(HomeSystem *, Device *));
void initSystemLog(SystemLog *a);
void addLog(SystemLog *l, int id, const char *msg);
void initHomeSystem(HomeSystem *a);
void registerDevice(HomeSystem *sys, Device d);
void showStatus(HomeSystem *sys);
Device *findDevice(HomeSystem *sys, int id);
void repairRoutine(HomeSystem *sys, Device *d);
void *backgroundMonitor(void *arg);
void sendCommand(HomeSystem *sys, CmdType, int devId);
void saveSystem(HomeSystem *sys, const char *filename);
void loadSystem(HomeSystem *sys, const char *filename);
void *loggerTread(void *arg);
void *networkThread(void *arg);
void *handleClient(void *arg);
void assignBehavior(Device *d);
void behavior_thermo(HomeSystem *sys, Device *d);
void behavior_light(HomeSystem *sys, Device *d);
void behavior_lock(HomeSystem *sys, Device *d);

#endif