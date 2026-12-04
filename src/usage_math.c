#include "usage_math.h"

unsigned usage_percent(double used, double total) {
    if (!(total > 0) || !(used > 0)) return 0;
    return used >= total ? 100 : (unsigned)(used * 100 / total + 0.5);
}

int usage_on_adapter(const wchar_t *instance, AdapterId adapter) {
    const wchar_t *luid = wcsstr(instance, L"luid_0x");
    if (!luid) return 0;
    wchar_t *rest;
    unsigned long high = wcstoul(luid + 5, &rest, 16);
    return !wcsncmp(rest, L"_0x", 3) && high == adapter.high && wcstoul(rest + 1, NULL, 16) == adapter.low;
}

double usage_add_engine(double busy[USAGE_ENGINE_LIMIT], const wchar_t *instance, double percent) {
    const wchar_t *engine = wcsstr(instance, L"_eng_");
    if (!engine) return 0;
    unsigned long id = wcstoul(engine + 5, NULL, 10);
    return id < USAGE_ENGINE_LIMIT ? (busy[id] += percent) : 0;
}
