#include "usage_math.h"
#include <assert.h>
#include <stdio.h>

static const AdapterId gpu = {0, 0x25ead};

static void test_percent(void) {
    assert(usage_percent(0, 100) == 0);
    assert(usage_percent(37.4, 100) == 37 && usage_percent(37.5, 100) == 38);
    assert(usage_percent(100, 100) == 100);
    assert(usage_percent(102.8, 100) == 100); /* Summed process shares can pass 100. */
    assert(usage_percent(24674709504.0, 25310527488.0) == 97);
    assert(usage_percent(5, 0) == 0 && usage_percent(-1, 100) == 0);
}

static void test_adapter(void) {
    /* Windows writes uppercase hex; PowerShell's Get-Counter shows the same names lowercased. */
    assert(usage_on_adapter(L"luid_0x00000000_0x00025EAD_phys_0", gpu));
    assert(usage_on_adapter(L"luid_0x00000000_0x00025ead_phys_0", gpu));
    assert(usage_on_adapter(L"pid_10504_luid_0x00000000_0x00025EAD_phys_0_eng_0_engtype_3D", gpu));
    assert(!usage_on_adapter(L"pid_10504_luid_0x00000000_0x0002BBE2_phys_0_eng_0_engtype_3D", gpu));
    assert(!usage_on_adapter(L"luid_0x00000001_0x00025EAD_phys_0", gpu));
    assert(!usage_on_adapter(L"luid_0x00000000", gpu));
    assert(!usage_on_adapter(L"_Total", gpu));
}

static void test_engines(void) {
    double busy[USAGE_ENGINE_LIMIT] = {0};
    /* Processes sum on one engine, while engines stay separate. */
    assert(usage_add_engine(busy, L"pid_1_luid_0x0_0x1_phys_0_eng_0_engtype_3D", 30) == 30);
    assert(usage_add_engine(busy, L"pid_2_luid_0x0_0x1_phys_0_eng_0_engtype_3D", 25) == 55);
    assert(usage_add_engine(busy, L"pid_1_luid_0x0_0x1_phys_0_eng_10_engtype_Copy", 5) == 5);
    assert(busy[0] == 55 && busy[10] == 5);
    assert(usage_add_engine(busy, L"pid_1_luid_0x0_0x1_phys_0_eng_63_engtype_Copy", 1) == 1);
    assert(usage_add_engine(busy, L"pid_1_luid_0x0_0x1_phys_0_eng_64_engtype_Copy", 1) == 0);
    assert(usage_add_engine(busy, L"luid_0x0_0x1_phys_0", 1) == 0);
}

int main(void) {
    test_percent();
    test_adapter();
    test_engines();
    puts("Usage percentages, adapter matching and engine totals passed.");
    return 0;
}
