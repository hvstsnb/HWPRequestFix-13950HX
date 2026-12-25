#include "HWPPolicy.hpp"

namespace {
uint32_t replaceByte(uint32_t word, unsigned shift, uint8_t value) {
    const uint32_t mask = static_cast<uint32_t>(0xff) << shift;
    return (word & ~mask) | (static_cast<uint32_t>(value) << shift);
}

// Alder Lake / Raptor Lake hybrid P-core scaling: 100000 / 78741 ~= 1.27.
// 325/256 agrees with (ratio * 100000 + 78740) / 78741 for every ratio 0..56.
uint8_t scalePcoreRequest(uint8_t ratio) {
    return static_cast<uint8_t>((static_cast<uint32_t>(ratio) * 325U + 254U) >> 8);
}

bool isECore(uint8_t highestPerformance, const HWPCpuProfile *profile) {
    // E-cores report their native 100 MHz ceiling (39 on 13900HX, 40 on
    // 13950HX); P-cores report ~69-71, so the gap is unambiguous.
    return highestPerformance != 0 && highestPerformance <= profile->eCoreHighestPerf;
}

uint8_t clampToHighest(uint32_t value, uint8_t highestPerformance) {
    return value > highestPerformance ? highestPerformance : static_cast<uint8_t>(value);
}
}

extern "C" void transformGeneralRequest(HWPRegisterFrame *frame, uint8_t mode,
                                         uint8_t highestPerformance,
                                         const HWPCpuProfile *profile) {
    if (!frame || !profile || highestPerformance == 0 ||
        (mode != 1 && mode != 2 && mode != 3
#ifdef HWP_PAYLOAD_TEST
         && mode != 6
#endif
         )) return;

    const uint8_t legacyTop = profile->legacyTopRequest;
    if (static_cast<uint32_t>(frame->rdx) != legacyTop) return;

    // XCPM's legacy 100 MHz ceiling (54 on 13900HX, 55 on 13950HX) is replaced
    // by the hardware HWP ceiling reported on this logical CPU via MSR 0x771.
    frame->rdx = highestPerformance;
    const bool eCore = isECore(highestPerformance, profile);
    const uint16_t desired = static_cast<uint16_t>(frame->rbx >> 16);

    if (mode == 1) {
        if (desired == legacyTop)
            frame->rbx = replaceByte(static_cast<uint32_t>(frame->rbx), 16, highestPerformance);
        return;
    }

    if (mode == 2) {
        if (desired <= legacyTop) frame->rbx = 0;
        return;
    }

    if (desired <= legacyTop) {
        const uint32_t converted = eCore
            ? desired
            : scalePcoreRequest(static_cast<uint8_t>(desired));
        frame->rbx = replaceByte(static_cast<uint32_t>(frame->rbx), 16,
                                 clampToHighest(converted, highestPerformance));
    }
}

extern "C" void transformCoreRequest(HWPRegisterFrame *frame, uint8_t mode,
                                      uint8_t highestPerformance,
                                      const HWPCpuProfile *profile) {
    if (!frame || !profile || highestPerformance == 0 ||
        (mode != 1 && mode != 2 && mode != 3
#ifdef HWP_PAYLOAD_TEST
         && mode != 4 && mode != 5
#endif
         )) return;

    const uint8_t highest = highestPerformance;
    const uint64_t packedMaximum = frame->rax;
    const uint8_t maximum = static_cast<uint8_t>(packedMaximum >> 8);
    const uint16_t desired = static_cast<uint16_t>(frame->r9 >> 16);

    if (isECore(highest, profile)) {
        if (maximum > highest)
            frame->rax = (packedMaximum & ~uint64_t(0xff00)) | (static_cast<uint64_t>(highest) << 8);
        if (mode == 2) {
            if (desired <= profile->legacyTopRequest)
                frame->r9 = static_cast<uint32_t>(frame->r9) & 0xff00ffffU;
        } else if (desired > highest) {
            frame->r9 = replaceByte(static_cast<uint32_t>(frame->r9), 16, highest);
        }
        return;
    }

    // P-core: only touch the XCPM request whose packed maximum was already
    // raised from legacyTopRequest to the hardware ceiling (0x4500 on the
    // 13900HX, 0x4600 on a 13950HX reporting 70).
    if (packedMaximum != (static_cast<uint64_t>(highest) << 8)) return;
    if (mode == 1) {
        if (desired == profile->legacyTopRequest)
            frame->r9 = replaceByte(static_cast<uint32_t>(frame->r9), 16, highest);
    } else if (mode == 2) {
        if (desired <= profile->legacyTopRequest)
            frame->r9 = static_cast<uint32_t>(frame->r9) & 0xff00ffffU;
    } else if (desired <= profile->legacyTopRequest) {
        frame->r9 = replaceByte(static_cast<uint32_t>(frame->r9), 16,
                                clampToHighest(scalePcoreRequest(static_cast<uint8_t>(desired)),
                                               highest));
    }
}
