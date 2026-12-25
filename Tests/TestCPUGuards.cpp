#include <cassert>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <initializer_list>
#include "CPUGuards.hpp"

int main() {
    CPUIdentity valid;
    valid.basic = {0x20, 0, 0, 0};
    valid.extended.a = 0x80000008;

    strcpy(valid.brand, "13th Gen Intel(R) Core(TM) i9-13950HX");
    assert(matchesCPUProfile(valid));
    auto profile = selectCPUProfile(valid);
    assert(profile && profile->legacyTopRequest == 55 &&
           profile->eCoreHighestPerf == 40 && profile->expectedPcoreHighest == 70);
    auto cpu = valid;
    strcpy(cpu.brand, " 13th Gen Intel(R) Core(TM) i9-13950HX   ");
    assert(matchesCPUProfile(cpu));

    strcpy(valid.brand, "13th Gen Intel(R) Core(TM) i9-13900HX");
    assert(matchesCPUProfile(valid));
    profile = selectCPUProfile(valid);
    assert(profile && profile->legacyTopRequest == 54 &&
           profile->eCoreHighestPerf == 39 && profile->expectedPcoreHighest == 69);
    cpu = valid;
    strcpy(cpu.brand, " 13th Gen Intel(R) Core(TM) i9-13900HX   ");
    assert(matchesCPUProfile(cpu));

    for (const char *brand : {"13th Gen Intel(R) Core(TM) i9-13980HX",
                             "13th Gen Intel(R) Core(TM) i9-13900K",
                             "13th Gen Intel(R) Core(TM) i7-13700HX",
                             "13th Gen Intel(R) Core(TM) i9-13950HX spoof", ""}) {
        cpu = valid;
        strcpy(cpu.brand, brand);
        assert(!matchesCPUProfile(cpu));
    }
    cpu = valid; cpu.extended.a = 0x80000003; assert(!matchesCPUProfile(cpu));
    cpu = valid; memset(cpu.brand, ' ', sizeof(cpu.brand)); assert(!matchesCPUProfile(cpu));
    cpu = valid; memset(cpu.brand, 'X', sizeof(cpu.brand)); assert(!matchesCPUProfile(cpu));
    auto live = readCPUIdentity();
    printf("Live CPUID: signature=0x%x, brand=%s\n", live.signature.a, live.brand);
    if (std::getenv("HWP_SKIP_LIVE_CPUID") == nullptr) {
        assert(matchesCPUProfile(live));
    } else {
        puts("NOTE: HWP_SKIP_LIVE_CPUID=1; skipped live CPU brand assertion (CI runner).");
    }
    puts("PASS: exact i9-13950HX/i9-13900HX brand guards, CPUID leaf bounds and malformed brands.");
}
