#ifndef FANCY_HS80_INPUT_H
#define FANCY_HS80_INPUT_H
#include <windows.h>

/* Start and stop on the tray thread. The device worker posts route changes. */
int hs80_input_start(void);
void hs80_input_stop(void);
HANDLE hs80_input_device(const wchar_t *interface_path);
void hs80_input_select(HANDLE button, HANDLE wheel, BYTE channel);
#endif
