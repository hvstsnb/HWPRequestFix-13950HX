#pragma once
#include <stdint.h>

// Per-CPU XCPM/HWP request parameters for 13th Gen Raptor Lake HX parts.
// XCPM issues HWP requests in legacy 100 MHz units, while P-cores use the
// Alder Lake / Raptor Lake hybrid scaling factor (100000 / 78741 ~= 1.27)
// in IA32_HWP_CAPABILITIES (MSR 0x771) and E-cores keep 100 MHz units.
// The actual P/E hardware ceilings are always read at runtime from MSR
// 0x771[7:0]; expectedPcoreHighest is diagnostic metadata only.
struct HWPCpuProfile {
    const char *brand;
    uint8_t legacyTopRequest;
    uint8_t eCoreHighestPerf;
    uint8_t expectedPcoreHighest;
};
