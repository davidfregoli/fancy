#define COBJMACROS
#include <windows.h>
#include <initguid.h>
#include <dxgi.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <stdlib.h>
#include "usage.h"
#include "usage_math.h"

#define COUNTER_FORMAT (PDH_FMT_DOUBLE | PDH_FMT_NOCAP100)
static PDH_HQUERY query;
static PDH_HCOUNTER engines, memory;
static AdapterId adapter;
static double vram_total;

/* The adapter with the most dedicated memory; Windows' software adapter has none. */
static BOOL find_adapter(void) {
    IDXGIFactory1 *factory;
    if (FAILED(CreateDXGIFactory1(&IID_IDXGIFactory1, (void **)&factory))) return FALSE;
    IDXGIAdapter1 *candidate;
    vram_total = 0;
    for (UINT i = 0; IDXGIFactory1_EnumAdapters1(factory, i, &candidate) == S_OK; ++i) {
        DXGI_ADAPTER_DESC1 desc;
        if (SUCCEEDED(IDXGIAdapter1_GetDesc1(candidate, &desc)) && (double)desc.DedicatedVideoMemory > vram_total) {
            vram_total = (double)desc.DedicatedVideoMemory;
            adapter = (AdapterId){(DWORD)desc.AdapterLuid.HighPart, desc.AdapterLuid.LowPart};
        }
        IDXGIAdapter1_Release(candidate);
    }
    IDXGIFactory1_Release(factory);
    return vram_total > 0;
}

void usage_open(void) {
    if (!find_adapter() || PdhOpenQueryW(NULL, 0, &query) != ERROR_SUCCESS) {
        query = NULL;
        return;
    }
    if (PdhAddEnglishCounterW(query, L"\\GPU Engine(*)\\Utilization Percentage", 0, &engines) != ERROR_SUCCESS ||
        PdhAddEnglishCounterW(query, L"\\GPU Adapter Memory(*)\\Dedicated Usage", 0, &memory) != ERROR_SUCCESS ||
        PdhCollectQueryData(query) != ERROR_SUCCESS) usage_close();
}

/* Both calls format the same collected sample, so the size cannot change between them. */
static PDH_FMT_COUNTERVALUE_ITEM_W *read_items(PDH_HCOUNTER counter, DWORD *count) {
    DWORD size = 0;
    if (PdhGetFormattedCounterArrayW(counter, COUNTER_FORMAT, &size, count, NULL) != (PDH_STATUS)PDH_MORE_DATA) return NULL;
    PDH_FMT_COUNTERVALUE_ITEM_W *items = malloc(size);
    if (items && PdhGetFormattedCounterArrayW(counter, COUNTER_FORMAT, &size, count, items) != ERROR_SUCCESS) {
        free(items);
        items = NULL;
    }
    return items;
}

static BOOL on_adapter(const PDH_FMT_COUNTERVALUE_ITEM_W *item) {
    return IsSuccessSeverity(item->FmtValue.CStatus) && usage_on_adapter(item->szName, adapter);
}

static unsigned read_gpu(void) {
    DWORD count = 0;
    PDH_FMT_COUNTERVALUE_ITEM_W *items = read_items(engines, &count);
    double busy[USAGE_ENGINE_LIMIT] = {0}, peak = 0;
    for (DWORD i = 0; items && i < count; ++i) {
        double total = on_adapter(&items[i]) ? usage_add_engine(busy, items[i].szName, items[i].FmtValue.doubleValue) : 0;
        if (total > peak) peak = total;
    }
    free(items);
    return usage_percent(peak, 100);
}

static unsigned read_vram(void) {
    DWORD count = 0;
    PDH_FMT_COUNTERVALUE_ITEM_W *items = read_items(memory, &count);
    unsigned percent = 0;
    for (DWORD i = 0; items && i < count; ++i)
        if (on_adapter(&items[i])) percent = usage_percent(items[i].FmtValue.doubleValue, vram_total);
    free(items);
    return percent;
}

void usage_read(unsigned *gpu, unsigned *vram, unsigned *ram) {
    *gpu = *vram = *ram = 0;
    MEMORYSTATUSEX status = {0};
    status.dwLength = sizeof status;
    if (GlobalMemoryStatusEx(&status)) *ram = status.dwMemoryLoad;
    if (query && PdhCollectQueryData(query) == ERROR_SUCCESS) {
        *gpu = read_gpu();
        *vram = read_vram();
    }
}

void usage_close(void) {
    if (query) PdhCloseQuery(query);
    query = NULL;
}
