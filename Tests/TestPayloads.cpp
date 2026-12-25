#include <cassert>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <sys/mman.h>
#include "CPUGuards.hpp"
#include "Payloads.hpp"

static const uint8_t generalDisplaced[] = {
    0x0f, 0xb6, 0xf0, 0xc1, 0xe6, 0x18, 0x48, 0x89,
    0xd0, 0x48, 0xc1, 0xe0, 0x08, 0x09, 0xde,
};
static const uint8_t coreDisplaced[] = {
    0x45, 0x09, 0xc1, 0x49, 0x09, 0xc1, 0x41, 0xc1,
    0xe2, 0x18, 0x48, 0x09, 0xcb, 0x83, 0xfe, 0x01,
};

struct Registers { uint64_t rax, rbx, rcx, rdx, rsi, rdi, r8, r9, r10, r11, flags; };
extern "C" void runPayload(Registers *, void *);

unsigned scaledDesired(unsigned desired) {
    return (desired * 100000U + 78740U) / 78741U;
}

void testLinuxRaptorLakeMapping() {
    unsigned previous = 0;
    for (unsigned ratio = 0; ratio <= 56; ++ratio) {
        const unsigned compact = (ratio * 325U + 254U) >> 8;
        const unsigned linuxValue = scaledDesired(ratio);
        assert(compact == linuxValue);
        assert(ratio == 0 || compact >= previous);
        previous = compact;
    }
    assert(scaledDesired(0) == 0);
    assert(scaledDesired(42) == 54);
    assert(scaledDesired(54) == 69);
    assert(scaledDesired(55) == 70);
}

void *code(const uint8_t *payload, size_t length, const uint8_t *displaced,
           size_t originalLength) {
    auto p = static_cast<uint8_t *>(mmap(nullptr, 4096, PROT_READ | PROT_WRITE,
                                        MAP_ANON | MAP_PRIVATE, -1, 0));
    assert(p != MAP_FAILED);
    memcpy(p, payload, length);
    memcpy(p + length, displaced, originalLength);
    p[length + originalLength] = 0xc3;
    assert(mprotect(p, 4096, PROT_READ | PROT_EXEC) == 0);
    return p;
}

void compare(Registers actual, Registers expected, void *patched, void *original) {
    runPayload(&actual, patched);
    runPayload(&expected, original);
    // AF and OF are undefined after multi-bit shifts in the displaced code.
    actual.flags &= 0xc5;
    expected.flags &= 0xc5;
    if (memcmp(&actual, &expected, sizeof(actual)) != 0) {
        assert(false && "patched payload differs from displaced kernel instructions");
    }
}

void testPayloadBuilder(const HWPControl &control) {
    const uint8_t source[24] {};
    uint8_t out[24];
    uint8_t tiny[7];
    memset(out, 0xa5, sizeof(out));
    memset(tiny, 0xa5, sizeof(tiny));
    assert(makePayload(tiny, source, source + 24, source + 8, &control) == 0);
    assert(makePayload(out, source, source + 24, source + 17, &control) == 0);
    assert(makePayload(out, source + 1, source + 24, source, &control) == 0);
    assert(makePayload(out, source + 24, source, source, &control) == 0);
    assert(makePayload(out, source, source, source, &control) == 0);
    assert(makePayload(out, nullptr, source + 24, source + 8, &control) == 0);
    assert(makePayload(out, source, nullptr, source + 8, &control) == 0);
    assert(makePayload(out, source, source + 24, nullptr, &control) == 0);
    assert(makePayload(out, source, source + 24, source + 8, nullptr) == 0);
    for (auto b : out) assert(b == 0xa5);
    for (auto b : tiny) assert(b == 0xa5);
    for (unsigned offset : {0U, 16U}) {
        assert(makePayload(out, source, source + 24, source + offset, &control) == 24);
        uintptr_t pointer = 0;
        memcpy(&pointer, out + offset, sizeof(pointer));
        assert(pointer == reinterpret_cast<uintptr_t>(&control));
        for (unsigned i = 0; i < 24; ++i)
            if (i < offset || i >= offset + sizeof(pointer)) assert(out[i] == source[i]);
    }
}

uint64_t randomValue() {
    static uint64_t state = 0xd1b54a32d192ed03ULL;
    state ^= state << 13;
    state ^= state >> 7;
    state ^= state << 17;
    return state;
}

// Independent expected-value model of HWPPolicy.cpp for one profile/core type.
void check(Registers input, uint8_t gate, unsigned maximum, unsigned desired,
           unsigned minimum, unsigned epp,
           const HWPCpuProfile &profile, uint8_t highestPerf,
           void *general, void *generalOriginal,
           void *core, void *coreOriginal) {
    const bool eCore = highestPerf <= profile.eCoreHighestPerf;
    input.rax = (input.rax & ~0xffULL) | epp;
    input.rbx = static_cast<uint64_t>(desired) << 16;
    input.rcx = minimum;
    input.rdx = maximum;
    auto expected = input;
    if ((gate == 1 || gate == 2 || gate == 3 || gate == 6) &&
        maximum == profile.legacyTopRequest) {
        expected.rdx = highestPerf;
        if (gate == 1 && desired == profile.legacyTopRequest) {
            expected.rbx = static_cast<uint64_t>(highestPerf) << 16;
        } else if (gate == 2 && desired <= profile.legacyTopRequest) {
            expected.rbx = 0;
        } else if ((gate == 3 || gate == 6) && desired <= profile.legacyTopRequest) {
            const unsigned converted = eCore ? desired : scaledDesired(desired);
            const unsigned capped = converted > highestPerf ? highestPerf : converted;
            expected.rbx = static_cast<uint64_t>(capped) << 16;
        }
    }
    compare(input, expected, general, generalOriginal);

    const bool coreActive = gate == 1 || gate == 2 || gate == 3 || gate == 4 || gate == 5;
    input.rax = static_cast<uint64_t>((!eCore && maximum == profile.legacyTopRequest)
                                      ? highestPerf : maximum) << 8;
    input.r9 = (static_cast<uint64_t>(desired) << 16) | minimum;
    input.r8 = static_cast<uint64_t>(epp) << 24;
    expected = input;
    if (coreActive) {
        if (eCore) {
            if (((expected.rax >> 8) & 255) > highestPerf)
                expected.rax = (expected.rax & ~0xff00ULL) | (static_cast<uint64_t>(highestPerf) << 8);
            if (gate == 2) {
                if (desired <= profile.legacyTopRequest)
                    expected.r9 = minimum;
            } else if (desired > highestPerf) {
                expected.r9 = (static_cast<uint64_t>(highestPerf) << 16) | minimum;
            }
        } else if (input.rax == (static_cast<uint64_t>(highestPerf) << 8)) {
            if (gate == 1) {
                if (desired == profile.legacyTopRequest)
                    expected.r9 = (static_cast<uint64_t>(highestPerf) << 16) | minimum;
            } else if (gate == 2) {
                if (desired <= profile.legacyTopRequest)
                    expected.r9 = minimum;
            } else if (desired <= profile.legacyTopRequest) {
                const unsigned converted = scaledDesired(desired);
                const unsigned capped = converted > highestPerf ? highestPerf : converted;
                expected.r9 = (static_cast<uint64_t>(capped) << 16) | minimum;
            }
        }
    }
    compare(input, expected, core, coreOriginal);
}

void runProfileSuite(HWPControl &control, const HWPCpuProfile &profile,
                     void *general, void *generalOriginal,
                     void *core, void *coreOriginal,
                     unsigned long &checks) {
    control.profile = &profile;
    for (uint8_t highestPerf : {profile.eCoreHighestPerf, profile.expectedPcoreHighest}) {
        control.testHighestPerformance = highestPerf;
        for (unsigned gate : {0U, 1U, 2U, 3U, 4U, 5U, 6U, 255U}) {
            control.mode = static_cast<uint8_t>(gate);
            for (unsigned desired : {0U, 1U, 38U, 39U, 40U, 41U, 42U, 53U,
                                     54U, 55U, 56U, 69U, 70U, 71U, 128U, 255U}) {
                for (unsigned maximum : {0U, 38U, 39U, 40U, 54U, 55U, 69U, 70U, 71U, 255U}) {
                    for (unsigned epp : {0U, 32U, 128U, 255U}) {
                        for (unsigned minimum : {0U, 1U, 4U, 54U, 55U, 255U}) {
                            Registers input {0xaabbccddeeff0000ULL, 0, 0, 0,
                                             0x0123456789abcdefULL, 0xfedcba9876543210ULL,
                                             0x1122334455667788ULL, 0, 0x8877665544332211ULL,
                                             0xaabbccddeeff0011ULL, 0x202 | ((desired << 3) & 0x8d5)};
                            check(input, gate, maximum, desired, minimum, epp,
                                  profile, highestPerf, general, generalOriginal, core, coreOriginal);
                            checks += 2;
                        }
                    }
                }
            }
        }
    }
}

int main() {
    testLinuxRaptorLakeMapping();
    CPUIdentity cpu13950 {}, cpu13900 {};
    cpu13950.extended.a = cpu13900.extended.a = 0x80000008;
    strcpy(cpu13950.brand, "13th Gen Intel(R) Core(TM) i9-13950HX");
    strcpy(cpu13900.brand, "13th Gen Intel(R) Core(TM) i9-13900HX");
    const HWPCpuProfile *p13950 = selectCPUProfile(cpu13950);
    const HWPCpuProfile *p13900 = selectCPUProfile(cpu13900);
    assert(p13950 && p13900);
    HWPControl control {0, transformGeneralRequest, transformCoreRequest, p13950, 0};
    testPayloadBuilder(control);
    uint8_t payload[512];
    size_t n = makePayload(payload, hwpGeneralStart, hwpGeneralEnd, hwpGeneralGate, &control);
    assert(n > 0 && n <= sizeof(payload));
    void *general = code(payload, n, generalDisplaced, sizeof(generalDisplaced));
    void *generalOriginal = code(payload, 0, generalDisplaced, sizeof(generalDisplaced));
    n = makePayload(payload, hwpCoreStart, hwpCoreEnd, hwpCoreGate, &control);
    assert(n > 0 && n <= sizeof(payload));
    void *core = code(payload, n, coreDisplaced, sizeof(coreDisplaced));
    void *coreOriginal = code(payload, 0, coreDisplaced, sizeof(coreDisplaced));
    unsigned long checks = 0;
    runProfileSuite(control, *p13950, general, generalOriginal, core, coreOriginal, checks);
    runProfileSuite(control, *p13900, general, generalOriginal, core, coreOriginal, checks);
    for (unsigned i = 0; i < 100000; ++i) {
        const HWPCpuProfile &profile = *(i % 2 == 0 ? p13950 : p13900);
        const uint8_t highestPerf = (i % 4 < 2)
            ? profile.eCoreHighestPerf : profile.expectedPcoreHighest;
        control.profile = &profile;
        control.testHighestPerformance = highestPerf;
        const uint8_t gates[] = {0, 1, 2, 3, 4, 5, 6, 255};
        control.mode = gates[i % (sizeof(gates) / sizeof(gates[0]))];
        const unsigned maximum = i % 3 == 0 ? profile.legacyTopRequest
                                            : i % 3 == 1 ? profile.expectedPcoreHighest
                                                         : (randomValue() & 255);
        const unsigned desired = i % 2 == 0 ? profile.legacyTopRequest : (randomValue() & 255);
        const unsigned minimum = i & 255;
        const unsigned epp = randomValue() & 255;
        Registers input {randomValue(), 0, 0, 0, randomValue(), randomValue(),
                         randomValue(), 0, randomValue(), randomValue(),
                         0x202 | (randomValue() & 0x8d5)};
        check(input, control.mode, maximum, desired, minimum, epp,
              profile, highestPerf, general, generalOriginal, core, coreOriginal);
        checks += 2;
    }
    printf("PASS: %lu C++ policy/assembly bridge comparisons; min/EPP boundaries, randomized registers/flags.\n", checks);
    puts("PASS: bounded payload construction; rejected layouts leave output untouched.");
    munmap(general, 4096); munmap(generalOriginal, 4096);
    munmap(core, 4096); munmap(coreOriginal, 4096);
}
