// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "../sound/Playout.h"
#include <array>
#include <cstdint>
#include <deque>
#include <vector>

namespace drmvideo {
enum class Codec { VVC, HEVC };
struct AccessUnit {
    uint64_t frame;  // Logical frame of the first fragment.
    uint32_t delta;  // 90 kHz ticks from that frame.
    bool randomAccess;
    std::vector<uint8_t> bytes;
    Codec codec = Codec::VVC;
};

constexpr unsigned maxQueuedUnits = 75;
// Free space for one more unit while preserving a decodable sequence.
void trimBacklog(std::deque<AccessUnit>& units, bool incomingRAP);

struct Rates {
    std::optional<double> kbps;
    double fps = 0;
};

struct Batch {
    uint64_t generation = 0;
    uint64_t frame = 0;
    bool unsupported = false;
    std::optional<playout::Anchor> audio;
    std::deque<AccessUnit> units;
};

// One fixed-size synchronous video field per logical frame, including fill.
class Stream {
public:
    void reset();
    enum Status { Pending, Complete, Invalid };
    std::optional<double> bitrateKbps(bool modeE) const;
    double frameRate(bool modeE) const;
    Status push(const std::vector<uint8_t>& field, uint64_t frame, bool modeE = false);
    Batch take(uint64_t frame);
    bool startsInterval(uint64_t frame) const { return first == frame; }
    // Present only on the first fragment of a marked interval.
    std::optional<unsigned> xheLag() const { return lag; }
private:
    struct Header {
        uint8_t flags, epoch;
        uint16_t sequence;
        uint32_t delta;
        uint16_t size;
        uint32_t crc;
    } header{};
    uint64_t first = 0;
    Status lost();
    std::optional<unsigned> lag;
    size_t stride = 0;
    struct Timestamp { uint64_t frame; uint32_t delta; };
    std::optional<Timestamp> previous, latest;
    size_t framesSeen = 0;
    std::vector<uint8_t> partial;
    Batch pending;
    std::optional<unsigned> compactBytes;
    unsigned age = 0;
};
}
