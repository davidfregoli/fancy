#ifndef FANCY_HID_DEVICE_H
#define FANCY_HID_DEVICE_H
#include <windows.h>
#include <cfgmgr32.h>

/* Shared by the device workers. Visits every present HID interface. */
typedef void (*HidVisitor)(const wchar_t *path, DEVINST parent, void *context);
void hid_each_interface(HidVisitor visit, void *context);
/* One whole report on a handle opened with FILE_FLAG_OVERLAPPED, or FALSE within 600 ms. */
BOOL hid_transfer(HANDLE file, BOOL write, BYTE *report, DWORD size);
#endif
