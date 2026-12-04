#ifndef FANCY_HARDWARE_H
#define FANCY_HARDWARE_H
#include <windows.h>
#include "config.h"
typedef struct {
    HANDLE device, mutex, owner;
    WORD port, base;
    BYTE mode[2], command[2];
    int saved, changed;
    char error[ERROR_LIMIT];
} Hardware;
typedef struct { BYTE mode[2], command[2], output[2]; unsigned rpm[2]; } FanState;
int hardware_open(Hardware *h, const wchar_t *module_path);
int hardware_read(Hardware *h, FanState *state);
int hardware_apply(Hardware *h, const unsigned percent[2]);
int hardware_restore(Hardware *h);
int hardware_close(Hardware *h);
int fancontrol_running(void);
#endif

