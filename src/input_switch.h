#ifndef FANCY_INPUT_SWITCH_H
#define FANCY_INPUT_SWITCH_H
#include <windows.h>
#include "config.h"

#define WM_SWITCH_STATUS (WM_APP + 12)
enum { INPUT_LOCAL, INPUT_CONNECTING, INPUT_REMOTE };
// directory is the process-lifetime installation path. A missing binding disables the switch.
int input_switch_configure(HWND owner, const wchar_t *directory, Hotkey hotkey);
void input_switch_suspend(void);
int input_switch_status(char error[ERROR_LIMIT]);
void input_switch_stop(void);
#endif
