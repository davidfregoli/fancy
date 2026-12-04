/* This Source Code Form is subject to the Mozilla Public License, v. 2.0.
 * Register protocol adapted from LibreHardwareMonitor (MPL-2.0):
 * PawnIo/PawnIo.cs, Motherboard/Lpc/{LpcIO,LpcPort,Nct677X}.cs.
 * Copyright LibreHardwareMonitor, Michael Moller and contributors.
 * See third_party/NOTICE.txt for the pinned reference and module license.
 * Only the observed ASUS B650E MAX GAMING WIFI / NCT6701D is supported.
 */
#include "hardware.h"
#include <tlhelp32.h>
#include <stdio.h>
#include <string.h>

#define IOCTL_LOAD ((41394u << 16) | (0x821u << 2))
#define IOCTL_EXECUTE ((41394u << 16) | (0x841u << 2))
static const WORD mode_reg[2] = {0x102, 0x202};
static const WORD command_reg[2] = {0x109, 0x209};
static const WORD output_reg[2] = {0x001, 0x003};
/* Preserve FanControl's tachometer pairing: control 0 -> fan 0, control 1 -> fan 4. */
static const WORD tach_reg[2] = {0x4b0, 0x4b8};

static int fail(Hardware *h, const char *why) {
    snprintf(h->error, sizeof h->error, "%s", why); return 0;
}
static int winfail(Hardware *h, const char *why) {
    snprintf(h->error, sizeof h->error, "%s (Windows error %lu)", why, (unsigned long)GetLastError()); return 0;
}
static int lock_bus(Hardware *h) {
    DWORD result = WaitForSingleObject(h->mutex, 1000);
    if (result == WAIT_OBJECT_0 || result == WAIT_ABANDONED) return 1;
    return fail(h, "Motherboard I/O mutex is busy");
}
static int call(Hardware *h, const char *name, const ULONGLONG *args, DWORD count, ULONGLONG *result) {
    struct { char name[32]; ULONGLONG args[2]; } request = {{0}, {0, 0}};
    DWORD returned = 0;
    if (count > 2 || strlen(name) >= sizeof request.name) return fail(h, "Invalid PawnIO request");
    strcpy(request.name, name);
    if (count) memcpy(request.args, args, count * sizeof *args);
    if (!DeviceIoControl(h->device, IOCTL_EXECUTE, &request, 32 + count * 8,
                         result, result ? 8 : 0, &returned, NULL)) return winfail(h, name);
    if (returned != (result ? 8u : 0u)) return fail(h, "PawnIO returned a short response");
    return 1;
}
static int outb(Hardware *h, WORD port, BYTE value) {
    ULONGLONG args[2] = {port, value}; return call(h, "ioctl_pio_outb", args, 2, NULL);
}
static int inb(Hardware *h, WORD port, BYTE *value) {
    ULONGLONG arg = port, result;
    if (!call(h, "ioctl_pio_inb", &arg, 1, &result)) return 0;
    *value = (BYTE)result; return 1;
}
static int sio_read(Hardware *h, BYTE reg, BYTE *value) {
    ULONGLONG arg = reg, result;
    if (!call(h, "ioctl_superio_inb", &arg, 1, &result)) return 0;
    *value = (BYTE)result; return 1;
}
static int sio_write(Hardware *h, BYTE reg, BYTE value) {
    ULONGLONG args[2] = {reg, value}; return call(h, "ioctl_superio_outb", args, 2, NULL);
}
static int sio_word(Hardware *h, BYTE reg, WORD *value) {
    ULONGLONG arg = reg, result;
    if (!call(h, "ioctl_superio_inw", &arg, 1, &result)) return 0;
    *value = (WORD)result; return 1;
}
static int read_byte(Hardware *h, WORD reg, BYTE *value) {
    return outb(h, h->base + 5, 0x4e) && outb(h, h->base + 6, (BYTE)(reg >> 8)) &&
           outb(h, h->base + 5, (BYTE)reg) && inb(h, h->base + 6, value);
}
static int write_byte(Hardware *h, WORD reg, BYTE value) {
    return outb(h, h->base + 5, 0x4e) && outb(h, h->base + 6, (BYTE)(reg >> 8)) &&
           outb(h, h->base + 5, (BYTE)reg) && outb(h, h->base + 6, value);
}
static const char *smbios_string(const BYTE *s, const BYTE *end, unsigned index) {
    if (!index) return "";
    while (s < end && *s) {
        const BYTE *nul = memchr(s, 0, (size_t)(end - s));
        if (!nul) return "";
        if (!--index) return (const char *)s;
        s = nul + 1;
    }
    return "";
}
static int check_board(Hardware *h) {
    /* RawSMBIOSData: 4 version bytes, DWORD length, then SMBIOS structures. */
    const DWORD provider = 0x52534d42u; /* 'RSMB' */
    UINT size = GetSystemFirmwareTable(provider, 0, NULL, 0);
    if (size < 8 || size > 1024 * 1024) return fail(h, "Cannot read motherboard identity");
    BYTE *data = HeapAlloc(GetProcessHeap(), 0, size);
    if (!data) return fail(h, "Out of memory reading motherboard identity");
    int found = 0;
    if (GetSystemFirmwareTable(provider, 0, data, size) == size) {
        DWORD length; memcpy(&length, data + 4, 4);
        if (length <= size - 8) {
            const BYTE *p = data + 8, *end = p + length;
            while (p + 4 <= end && p[1] >= 4 && p + p[1] <= end) {
                const BYTE *strings = p + p[1];
                if (p[0] == 2 && p[1] >= 6) {
                    found = !strcmp(smbios_string(strings, end, p[4]), "ASUSTeK COMPUTER INC.") &&
                            !strcmp(smbios_string(strings, end, p[5]), "B650E MAX GAMING WIFI");
                    break;
                }
                const BYTE *next = strings;
                while (next + 1 < end && (next[0] || next[1])) ++next;
                if (next + 1 >= end) break;
                p = next + 2;
            }
        }
    }
    HeapFree(GetProcessHeap(), 0, data);
    return found ? 1 : fail(h, "This build only supports ASUS B650E MAX GAMING WIFI");
}
int fancontrol_running(void) {
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return -1;
    PROCESSENTRY32W entry = {0}; entry.dwSize = sizeof entry;
    int found = 0;
    if (Process32FirstW(snapshot, &entry)) do {
        if (!_wcsicmp(entry.szExeFile, L"FanControl.exe") || !_wcsicmp(entry.szExeFile, L"FanControl.Service.exe")) { found = 1; break; }
    } while (Process32NextW(snapshot, &entry));
    CloseHandle(snapshot); return found;
}
static int discover(Hardware *h) {
    for (ULONGLONG slot = 0; slot < 2; ++slot) {
        BYTE id = 0, revision = 0, selected = 0, active = 0, options = 0;
        WORD base = 0, verify = 0;
        h->port = slot ? 0x4e : 0x2e;
        if (!call(h, "ioctl_select_slot", &slot, 1, NULL)) return 0;
        int ok = outb(h, h->port, 0x87) && outb(h, h->port, 0x87) &&
                 sio_read(h, 0x20, &id) && sio_read(h, 0x21, &revision);
        if (!ok || id != 0xd8 || revision != 0x06) {
            int exited = outb(h, h->port, 0xaa);
            if (!ok || !exited) return 0;
            continue;
        }
        /* FindBars changes the selected logical device; restore it even on error. */
        int have_selected = sio_read(h, 0x07, &selected);
        ok = have_selected && call(h, "ioctl_find_bars", NULL, 0, NULL) &&
             sio_write(h, 0x07, 0x0b) && sio_read(h, 0x30, &active) &&
             sio_word(h, 0x60, &base) && sio_word(h, 0x60, &verify);
        if (ok && (!active || base != verify || base < 0x100 || base > 0xfff8 || (base & 7)))
            ok = fail(h, "Unexpected NCT6701D runtime address or disabled monitor; no fan writes performed");
        if (ok) {
            ok = sio_read(h, 0x28, &options);
            if (ok && (options & 0x10)) ok = sio_write(h, 0x28, (BYTE)(options & ~0x10));
        }
        if (have_selected && !sio_write(h, 0x07, selected)) ok = 0;
        if (!outb(h, h->port, 0xaa)) ok = 0;
        if (!ok) return 0;
        h->base = base;
        return 1;
    }
    return fail(h, "NCT6701D (chip ID D806) not found; no fan writes performed");
}
static int read_locked(Hardware *h, FanState *s) {
    memset(s, 0, sizeof *s);
    for (unsigned i = 0; i < 2; ++i) {
        BYTE high, low;
        if (!read_byte(h, mode_reg[i], &s->mode[i]) || !read_byte(h, command_reg[i], &s->command[i]) ||
            !read_byte(h, output_reg[i], &s->output[i]) || !read_byte(h, tach_reg[i], &high) || !read_byte(h, tach_reg[i] + 1, &low)) return 0;
        unsigned count = ((unsigned)high << 5) | (low & 0x1fu);
        s->rpm[i] = count > 0x15 && count < 0x1fff ? 1350000u / count : 0;
    }
    return 1;
}
int hardware_open(Hardware *h, const wchar_t *module_path) {
    memset(h, 0, sizeof *h);
    if (!check_board(h)) return 0;
    if (fancontrol_running() != 0) return fail(h, "Exit FanControl and its service before starting Fancy (or process scan failed)");
    h->owner = CreateMutexW(NULL, TRUE, L"Global\\Fancy.Hardware.1");
    if (!h->owner) return winfail(h, "Cannot acquire exclusive Fancy hardware access");
    if (GetLastError() == ERROR_ALREADY_EXISTS) { CloseHandle(h->owner); h->owner = NULL; return fail(h, "Another Fancy app or probe owns the hardware"); }
    h->mutex = CreateMutexW(NULL, FALSE, L"Global\\Access_ISABUS.HTP.Method");
    if (!h->mutex) { winfail(h, "Cannot open motherboard I/O mutex"); goto failed; }
    h->device = CreateFileW(L"\\\\?\\GLOBALROOT\\Device\\PawnIO", GENERIC_READ | GENERIC_WRITE,
                            FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h->device == INVALID_HANDLE_VALUE) { h->device = NULL; winfail(h, "Cannot open PawnIO; run as administrator and check the signed driver is installed"); goto failed; }
    HANDLE file = CreateFileW(module_path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (file == INVALID_HANDLE_VALUE) { winfail(h, "Cannot open LpcIO.bin beside Fancy"); goto failed; }
    DWORD size = GetFileSize(file, NULL), read = 0, returned = 0;
    BYTE *blob = size > 0 && size <= 1024 * 1024 ? HeapAlloc(GetProcessHeap(), 0, size) : NULL;
    int loaded = blob && ReadFile(file, blob, size, &read, NULL) && read == size &&
                 DeviceIoControl(h->device, IOCTL_LOAD, blob, size, NULL, 0, &returned, NULL);
    if (!loaded) winfail(h, "Cannot load signed LpcIO.bin");
    if (blob) HeapFree(GetProcessHeap(), 0, blob);
    CloseHandle(file);
    if (!loaded || !lock_bus(h)) goto failed;
    FanState state;
    int ok = discover(h) && read_locked(h, &state);
    if (ok) {
        memcpy(h->mode, state.mode, 2); memcpy(h->command, state.command, 2); h->saved = 1;
    }
    ReleaseMutex(h->mutex);
    if (ok) return 1;
failed:
    hardware_close(h);
    return 0;
}
int hardware_read(Hardware *h, FanState *s) {
    if (!h->saved || !lock_bus(h)) return 0;
    int ok = read_locked(h, s); ReleaseMutex(h->mutex); return ok;
}
static int write_state(Hardware *h, const BYTE modes[2], const BYTE commands[2]) {
    int ok = 1;
    for (unsigned i = 0; i < 2; ++i) {
        /* Restore command before mode so automatic control is the last write. */
        if (!write_byte(h, command_reg[i], commands[i])) ok = 0;
        if (!write_byte(h, mode_reg[i], modes[i])) ok = 0;
    }
    for (unsigned i = 0; i < 2; ++i) {
        BYTE mode, command;
        if (!read_byte(h, mode_reg[i], &mode) || !read_byte(h, command_reg[i], &command)) ok = 0;
        else if (mode != modes[i] || command != commands[i]) { fail(h, "Fan register readback mismatch"); ok = 0; }
    }
    return ok;
}
int hardware_apply(Hardware *h, const unsigned percent[2]) {
    if (percent[0] > 100 || percent[1] > 100) return fail(h, "Fan percentage outside 0..100");
    if (!h->saved) return fail(h, "Hardware is not initialized");
    if (fancontrol_running() != 0) return fail(h, "FanControl is running; stop it before controlling fans with Fancy");
    if (!lock_bus(h)) return 0;
    BYTE modes[2] = {0, 0}, commands[2] = {(BYTE)pwm_byte(percent[0]), (BYTE)pwm_byte(percent[1])};
    h->changed = 1; /* Even a partial write must be restored on failure. */
    int ok = write_state(h, modes, commands);
    if (!ok) {
        char original[ERROR_LIMIT]; strcpy(original, h->error);
        if (write_state(h, h->mode, h->command)) { h->changed = 0; strcpy(h->error, original); }
        else fail(h, "Fan write and restoration both failed; check cooling / reboot to restore firmware control");
    }
    ReleaseMutex(h->mutex); return ok;
}
int hardware_restore(Hardware *h) {
    if (!h->changed) return 1;
    if (!lock_bus(h)) return 0;
    int ok = write_state(h, h->mode, h->command);
    if (ok) h->changed = 0;
    ReleaseMutex(h->mutex); return ok;
}
int hardware_close(Hardware *h) {
    int ok = hardware_restore(h);
    if (h->device) CloseHandle(h->device);
    if (h->mutex) CloseHandle(h->mutex);
    if (h->owner) CloseHandle(h->owner);
    h->device = h->mutex = h->owner = NULL; h->saved = h->changed = 0;
    return ok;
}
