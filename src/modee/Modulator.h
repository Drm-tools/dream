// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "Waveform.h"
#include <memory>
#include <string>

namespace modee {
struct Programme {
    std::string label = "Dream DRM+";
    int serviceId = 0xD00001;
    bool qam16 = false;
    int protection = 2;
    bool robustSDC = false;
    // One MOT packet per 100 ms logical frame, including header and CRC.
    static constexpr int SlideBytes = 64;
    bool slideshow = false;
    int videoBytes = 0; // Dedicated video stream in bytes per logical frame
    int audioBytes = 0; // signalled stream size per logical frame, excluding MSC fill
    int availableBytes() const { return muxBytes(qam16,protection) - (slideshow ? SlideBytes : videoBytes); }
    std::vector<uint8_t> type9;
    std::string signLanguage;
};

using LogicalFrames = std::array<Bits,4>;
struct MdiSuperframe {
    LogicalFrames msc, fac;
    Bits sdc;
    bool qam16 = false, robustSDC = false;
    int protection = 0;
};

void append(Bits& bits, unsigned value, int width);

// Each call consumes four 100 ms logical frames and returns 400 ms of
// complex baseband. Interleaving and output filtering persist across calls.
class Modulator {
public:
    Modulator(); // externally supplied signalling
    SymbolsIQ modulate(const MdiSuperframe&);
    explicit Modulator(const Programme&);
    ~Modulator();
    SymbolsIQ modulate(const LogicalFrames&);
private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
}
