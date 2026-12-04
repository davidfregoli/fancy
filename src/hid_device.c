#include <windows.h>
#include <setupapi.h>
#include <hidsdi.h>
#include <stdlib.h>
#include "hid_device.h"

void hid_each_interface(HidVisitor visit, void *context) {
    GUID guid;
    HidD_GetHidGuid(&guid);
    HDEVINFO list = SetupDiGetClassDevsW(&guid, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (list == INVALID_HANDLE_VALUE) return;
    SP_DEVICE_INTERFACE_DATA iface = {0};
    iface.cbSize = sizeof iface;
    for (DWORD i = 0; SetupDiEnumDeviceInterfaces(list, NULL, &guid, i, &iface); ++i) {
        DWORD size = 0;
        SetupDiGetDeviceInterfaceDetailW(list, &iface, NULL, 0, &size, NULL);
        if (!size) continue;
        PSP_DEVICE_INTERFACE_DETAIL_DATA_W detail = malloc(size);
        if (!detail) break;
        detail->cbSize = sizeof *detail;
        SP_DEVINFO_DATA info = {0};
        info.cbSize = sizeof info;
        if (SetupDiGetDeviceInterfaceDetailW(list, &iface, detail, size, NULL, &info)) {
            DEVINST parent;
            if (CM_Get_Parent(&parent, info.DevInst, 0) == CR_SUCCESS)
                visit(detail->DevicePath, parent, context);
        }
        free(detail);
    }
    SetupDiDestroyDeviceInfoList(list);
}

/* Always drain a cancelled operation before its buffer or OVERLAPPED expires. */
static void cancel_io(HANDLE file, OVERLAPPED *io) {
    DWORD ignored;
    CancelIoEx(file, io);
    GetOverlappedResult(file, io, &ignored, TRUE);
}

BOOL hid_transfer(HANDLE file, BOOL write, BYTE *report, DWORD size) {
    OVERLAPPED io = {0};
    io.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!io.hEvent) return FALSE;
    DWORD count = 0;
    BOOL ok = write ? WriteFile(file, report, size, &count, &io)
                    : ReadFile(file, report, size, &count, &io);
    if (!ok && GetLastError() == ERROR_IO_PENDING) {
        if (WaitForSingleObject(io.hEvent, 600) == WAIT_OBJECT_0)
            ok = GetOverlappedResult(file, &io, &count, FALSE);
        else cancel_io(file, &io);
    }
    CloseHandle(io.hEvent);
    return ok && count == size;
}
