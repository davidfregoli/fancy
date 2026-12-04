#include "switch_worker.h"
#include <winhttp.h>
#include <wincrypt.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define HOST L"fancy-switch.5800x3d.stge.it"

typedef struct {
    HINTERNET client, connection;
    wchar_t authorization[80], id[33];
    unsigned sequence;
} Remote;

static int load_key(const wchar_t *path, wchar_t authorization[80]) {
    BYTE protected_key[2048];
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (file == INVALID_HANDLE_VALUE) return 0;
    DATA_BLOB stored = {0, protected_key}, key = {0};
    int ok = ReadFile(file, protected_key, sizeof protected_key, &stored.cbData, NULL);
    CloseHandle(file);
    if (!ok || !CryptUnprotectData(&stored, NULL, NULL, NULL, NULL, CRYPTPROTECT_UI_FORBIDDEN, &key)) return 0;
    static const wchar_t prefix[] = L"Authorization: Bearer ";
    size_t prefix_len = sizeof prefix / sizeof *prefix - 1;
    wcscpy(authorization, prefix);
    ok = key.cbData == 44 && MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
            (char *)key.pbData, 44, authorization + prefix_len, 44) == 44;
    if (ok) authorization[prefix_len + 44] = 0;
    SecureZeroMemory(key.pbData, key.cbData);
    LocalFree(key.pbData);
    return ok;
}

static DWORD post(Remote *remote, const wchar_t *path, const void *body, DWORD size, int opening) {
    HINTERNET req = WinHttpOpenRequest(remote->connection, L"POST", path, NULL, WINHTTP_NO_REFERER,
                                       WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (!req) return 0;
    DWORD disable = WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
    DWORD status = 0, len = sizeof status;
    if (WinHttpSetOption(req, WINHTTP_OPTION_DISABLE_FEATURE, &disable, sizeof disable) &&
        WinHttpSendRequest(req, remote->authorization, (DWORD)-1, (void *)body, size, size, 0) &&
        WinHttpReceiveResponse(req, NULL))
        WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            NULL, &status, &len, NULL);
    if (opening && status == 201) {
        char id[32]; DWORD got = 0, total = 0;
        while (total < sizeof id && WinHttpReadData(req, id + total, sizeof id - total, &got) && got) total += got;
        if (total != sizeof id) status = 0;
        for (unsigned i = 0; status && i < sizeof id; ++i) {
            if (!((id[i] >= '0' && id[i] <= '9') || (id[i] >= 'a' && id[i] <= 'f'))) status = 0;
            else remote->id[i] = (wchar_t)id[i];
        }
    }
    WinHttpCloseHandle(req);
    return status;
}

static int read_bytes(HANDLE pipe, void *buffer, DWORD size) {
    BYTE *p = buffer;
    while (size) {
        DWORD got;
        if (!ReadFile(pipe, p, size, &got, NULL) || !got) return 0;
        p += got;
        size -= got;
    }
    return 1;
}

static int run(HANDLE pipe, HANDLE ack, Remote *remote) {
    // Fancy creates this process with its installation directory as the working directory.
    if (!load_key(L"input-switch.key", remote->authorization)) return WORKER_PAIRING;
    remote->client = WinHttpOpen(L"Fancy input switch/1", WINHTTP_ACCESS_TYPE_NO_PROXY, NULL, NULL, 0);
    if (!remote->client || !WinHttpSetTimeouts(remote->client, 1500, 1500, 1200, 4000)) return WORKER_NETWORK;
    remote->connection = WinHttpConnect(remote->client, HOST, INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (!remote->connection) return WORKER_NETWORK;
    DWORD status = post(remote, L"/v1/open", NULL, 0, 1);
    if (status != 201) return status ? WORKER_HTTP_BASE + (int)status : WORKER_NETWORK;
    WinHttpSetTimeouts(remote->client, 1500, 1200, 1200, 1200);
    wchar_t path[80];
    int result = 0;
    SwitchFrame frame;
    for (;;) {
        if (!SetEvent(ack)) { result = WORKER_IPC; break; }
        if (!read_bytes(pipe, &frame.count, sizeof frame.count)) break;
        if (frame.count > SWITCH_BATCH_LIMIT) { result = WORKER_IPC; break; }
        DWORD size = frame.count * sizeof *frame.events;
        if (!read_bytes(pipe, frame.events, size)) break;
        swprintf(path, 80, L"/v1/%ls/%u", remote->id, remote->sequence++);
        status = post(remote, path, frame.events, size, 0);
        if (status != 204) {
            result = status ? WORKER_HTTP_BASE + (int)status : WORKER_NETWORK;
            break;
        }
    }
    swprintf(path, 80, L"/v1/%ls/close", remote->id);
    post(remote, path, NULL, 0, 0);
    return result;
}

int wmain(int argc, wchar_t **argv) {
    if (argc != 3) return WORKER_IPC;
    wchar_t *end;
    HANDLE pipe = (HANDLE)(uintptr_t)wcstoull(argv[1], &end, 16);
    if (*end || GetFileType(pipe) != FILE_TYPE_PIPE) return WORKER_IPC;
    HANDLE ack = (HANDLE)(uintptr_t)wcstoull(argv[2], &end, 16);
    if (*end || !ack) return WORKER_IPC;
    Remote remote = {0};
    int result = run(pipe, ack, &remote);
    if (remote.connection) WinHttpCloseHandle(remote.connection);
    if (remote.client) WinHttpCloseHandle(remote.client);
    SecureZeroMemory(&remote, sizeof remote);
    return result;
}
