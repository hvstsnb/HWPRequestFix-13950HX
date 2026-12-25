#pragma once
#include <stddef.h>
#include <stdint.h>
#include "HWPCpuProfile.hpp"

struct HWPRegisterFrame {
    uint64_t r15, r14, r13, r12, r11, r10, r9, r8;
    uint64_t rbp, rdi, rsi, rdx, rcx, rbx, rax, rflags;
};

// Shared between the assembly bridge and the C++ policy. Offsets are part of
// the Payloads.S ABI and must not change without updating the assembly.
struct HWPControl {
    volatile uint8_t mode;
    void (*general)(HWPRegisterFrame *, uint8_t, uint8_t, const HWPCpuProfile *);
    void (*core)(HWPRegisterFrame *, uint8_t, uint8_t, const HWPCpuProfile *);
    const HWPCpuProfile *profile;
    uint8_t testHighestPerformance; // Simulated MSR 0x771[7:0], HWP_PAYLOAD_TEST only.
};

static_assert(sizeof(HWPRegisterFrame) == 16 * sizeof(uint64_t), "Unexpected saved register frame");
static_assert(offsetof(HWPControl, mode) == 0 &&
              offsetof(HWPControl, general) == 8 &&
              offsetof(HWPControl, core) == 16 &&
              offsetof(HWPControl, profile) == 24 &&
              offsetof(HWPControl, testHighestPerformance) == 32,
              "Assembly control-block offsets changed");

extern "C" void transformGeneralRequest(HWPRegisterFrame *frame, uint8_t mode,
                                         uint8_t highestPerformance,
                                         const HWPCpuProfile *profile);
extern "C" void transformCoreRequest(HWPRegisterFrame *frame, uint8_t mode,
                                      uint8_t highestPerformance,
                                      const HWPCpuProfile *profile);
