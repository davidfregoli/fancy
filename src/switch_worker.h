#ifndef FANCY_SWITCH_WORKER_H
#define FANCY_SWITCH_WORKER_H
#include "switch_link.h"

#define SWITCH_WORKER_NAME L"fancy-switch.exe"
enum { SWITCH_BATCH_LIMIT = 256, WORKER_PAIRING = 1, WORKER_NETWORK, WORKER_IPC, WORKER_HTTP_BASE = 1000 };
// One frame in flight. The helper signals the acknowledgement event after /open
// and after the receiver has applied each frame. Closing the pipe ends the session.
typedef struct { DWORD count; SwitchEvent events[SWITCH_BATCH_LIMIT]; } SwitchFrame;
#endif
