#pragma once
#include <stddef.h>
#include <stdint.h>
#include "HWPCpuProfile.hpp"

struct CPUIDResult { uint32_t a, b, c, d; };

inline CPUIDResult readCPUID(uint32_t leaf) {
    CPUIDResult r;
    __asm__ volatile("cpuid" : "=a"(r.a), "=b"(r.b), "=c"(r.c), "=d"(r.d)
                     : "a"(leaf), "c"(0));
    return r;
}

struct CPUIdentity {
    CPUIDResult basic {}, signature {}, power {}, extended {};
    char brand[49] {};
};

inline CPUIdentity readCPUIdentity() {
    CPUIdentity cpu;
    cpu.basic = readCPUID(0);
    cpu.extended = readCPUID(0x80000000);
    if (cpu.basic.a >= 1) cpu.signature = readCPUID(1);
    if (cpu.basic.a >= 6) cpu.power = readCPUID(6);
    if (cpu.extended.a >= 0x80000004) {
        for (unsigned i = 0; i < 3; ++i) {
            auto r = readCPUID(0x80000002 + i);
            const uint32_t words[] = {r.a, r.b, r.c, r.d};
            for (unsigned j = 0; j < 16; ++j)
                cpu.brand[i * 16 + j] = static_cast<char>(words[j / 4] >> (8 * (j % 4)));
        }
    }
    return cpu;
}

template <size_t N>
inline bool brandEquals(const char (&brand)[N], const char *expected) {
    unsigned offset = 0;
    while (offset + 1 < N && brand[offset] == ' ') ++offset;
    for (unsigned i = 0; expected[i] != '\0'; ++i) {
        if (offset + 1 >= N || brand[offset++] != expected[i]) return false;
    }
    while (offset + 1 < N && brand[offset] == ' ') ++offset;
    return brand[offset] == '\0';
}

inline const HWPCpuProfile *selectCPUProfile(const CPUIdentity &cpu) {
    if (cpu.extended.a < 0x80000004) return nullptr;
    static const HWPCpuProfile profiles[] = {
        // 8P+16E, 5.5 GHz P-core (55 * 100000 / 78741 = 69.85 -> 70), 4.0 GHz E-core.
        {"13th Gen Intel(R) Core(TM) i9-13950HX", 55, 40, 70},
        // 8P+16E, 5.4 GHz P-core (54 * 100000 / 78741 = 68.58 -> 69), 3.9 GHz E-core.
        {"13th Gen Intel(R) Core(TM) i9-13900HX", 54, 39, 69},
    };
    for (const auto &profile : profiles) {
        if (brandEquals(cpu.brand, profile.brand)) return &profile;
    }
    return nullptr;
}

inline bool matchesCPUProfile(const CPUIdentity &cpu) {
    return selectCPUProfile(cpu) != nullptr;
}
