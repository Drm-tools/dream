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
    uint64_t frame;  // Logical frame of the first packet of fragment zero.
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

// Packet CRC and first/last handling belong to CDataDecoder. This stage only
// sees complete data units, including a timestamp for the first packet.
class Stream {
public:
    void reset();
    void beginFrame();
    std::optional<double> bitrateKbps(bool modeE) const;
    double frameRate(bool modeE) const;
    void push(const std::vector<uint8_t>& du, uint64_t frame);
    void lost();
    Batch take(uint64_t frame);
private:
    struct Header {
        uint8_t flags, epoch;
        uint16_t sequence;
        uint32_t delta;
        uint16_t size;
        uint32_t crc;
    } header{};
    uint64_t first = 0;
    bool synced = false;
    struct Timestamp { uint64_t frame; uint32_t delta; };
    std::optional<Timestamp> previous, latest;
    std::array<uint32_t,20> payloadBytes{};
    size_t framesSeen = 0;
    std::vector<uint8_t> partial;
    Batch pending;
    void enqueue(AccessUnit);
    std::optional<unsigned> compactBytes;
    unsigned age = 0;
};
}
