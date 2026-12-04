#include "hardware.h"
#include <stdio.h>
#include <wchar.h>
#include <string.h>

int wmain(int argc, wchar_t **argv) {
    wchar_t path[32768];
    DWORD length = GetModuleFileNameW(NULL, path, 32768);
    if (!length || length >= 32768 - 16) return 1;
    wchar_t *slash = wcsrchr(path, L'\\'); if (!slash) return 1;
    wcscpy(slash + 1, L"LpcIO.bin");
    FILE *out = stdout;
    int test = 0;
    for (int i = 1; i < argc; ++i) {
        if (!wcscmp(argv[i], L"--test-presets")) test = 1;
        else if (!wcscmp(argv[i], L"--output") && i + 1 < argc) { out = _wfopen(argv[++i], L"w"); if (!out) return 2; }
        else { fputs("Usage: fancy_probe [--test-presets] [--output file]\n", stderr); return 2; }
    }
    Hardware h; FanState before, after;
    int ok = hardware_open(&h, path);
    if (ok) ok = hardware_read(&h, &before);
    if (ok) {
        fprintf(out, "ASUS B650E MAX GAMING WIFI / NCT6701D; port=0x%X base=0x%X\n", h.port, h.base);
        for (unsigned i = 0; i < 2; ++i) fprintf(out, "Fan #%u: mode=%u command=%u output=%u RPM=%u\n", i + 1, before.mode[i], before.command[i], before.output[i], before.rpm[i]);
    }
    if (ok && test) {
        const unsigned presets[][2] = {{40,70}, {60,80}, {100,100}};
        for (unsigned n = 0; n < 3 && ok; ++n) {
            ok = hardware_apply(&h, presets[n]);
            if (!ok) break;
            Sleep(4000);
            ok = hardware_read(&h, &after);
            if (ok) fprintf(out, "Preset %u/%u: command=%u/%u output=%u/%u RPM=%u/%u\n",
                            presets[n][0], presets[n][1], after.command[0], after.command[1], after.output[0], after.output[1], after.rpm[0], after.rpm[1]);
        }
        if (!hardware_restore(&h)) ok = 0;
        if (ok) ok = hardware_read(&h, &after);
        if (ok && (memcmp(before.mode, after.mode, 2) || memcmp(before.command, after.command, 2))) {
            strcpy(h.error, "Original registers were not restored"); ok = 0;
        }
        if (ok) fputs("All presets applied; original mode and command registers restored and verified.\n", out);
    }
    if (!ok) fprintf(out, "ERROR: %s\n", h.error);
    if (!hardware_close(&h)) { fprintf(out, "RESTORE ERROR: %s\n", h.error); ok = 0; }
    if (out != stdout) fclose(out);
    return ok ? 0 : 1;
}
