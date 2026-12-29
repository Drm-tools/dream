// SPDX-License-Identifier: GPL-2.0-or-later
#include "VideoStream.h"
#include <algorithm>
#include <iterator>
#include <numeric>
#include <zlib.h>

namespace drmvideo {
namespace {
uint16_t get16(const uint8_t* b) { return uint16_t(b[0]) << 8 | b[1]; }
uint32_t get32(const uint8_t* b) { return uint32_t(get16(b)) << 16 | get16(b+2); }
}

void trimBacklog(std::deque<AccessUnit>& units, bool incomingRAP)
{
    if (!incomingRAP) {
        const auto rap = std::find_if(units.rbegin(), units.rend(),
                                      [](const AccessUnit& au) { return au.randomAccess; });
        if (rap != units.rend() && std::prev(rap.base()) != units.begin()) {
            units.erase(units.begin(), std::prev(rap.base()));
            return;
        }
    }
    units.clear();
}

void Stream::reset()
{
    lost();
    payloadBytes.fill(0);
    framesSeen = 0;
    compactBytes.reset();
    pending.unsupported = false;
    pending.units.clear();
    ++pending.generation;
}

void Stream::beginFrame()
{
    // Advance on every logical MSC frame, including those carrying only fill.
    std::move_backward(payloadBytes.begin(), payloadBytes.end()-1, payloadBytes.end());
    payloadBytes.front() = 0;
    if (compactBytes && age < 40) ++age;
    if (framesSeen < payloadBytes.size()) ++framesSeen;
}

std::optional<double> Stream::bitrateKbps(bool modeE) const
{
    // Two seconds of 100 ms (Mode E) or 400 ms (DRM30) logical frames.
    const size_t count = modeE ? 20 : 5;
    if (framesSeen < count || pending.unsupported) return std::nullopt;
    // Packed sequences complete in different logical frames. Report the last
    // complete two-second sample, allowing one interval of arrival jitter.
    if (compactBytes) return age < 2*count ? *compactBytes * 8.0 / 2000 : 0.;
    const auto bytes = std::accumulate(payloadBytes.begin(), payloadBytes.begin()+count, 0u);
    return bytes * 8.0 / 2000;
}

double Stream::frameRate(bool modeE) const
{
    // Use consecutive presentation times. Several pictures can arrive in a
    // single MSC frame and the last logical frame may contain only padding.
    if (!previous || !latest || latest->frame < previous->frame) return 0;
    const auto frames = latest->frame - previous->frame;
    const int64_t ticks = int64_t(frames) * (modeE ? 9000 : 36000)
                        + latest->delta - previous->delta;
    return ticks >= 3000 && ticks <= 11250 ? 90000.0 / double(ticks) : 0;
}

void Stream::lost()
{
    partial.clear();
    synced = false;
    previous.reset();
    latest.reset();
}

Batch Stream::take(uint64_t frame)
{
    Batch result;
    result.frame = frame;
    result.generation = pending.generation;
    result.unsupported = pending.unsupported;
    result.units.swap(pending.units);
    return result;
}

void Stream::push(const std::vector<uint8_t>& du, uint64_t frame)
{
    if (du.size()==1 && du.front()==0 && partial.empty()) return;
    if (du.size()<=16 || du.size()>8*121) return lost();
    const auto* p = du.data();
    const Header h{p[0],p[1],get16(p+2),get32(p+4),get16(p+8),get32(p+12)};
    const uint16_t offset = get16(p+10);
    const bool rap = h.flags & 2;
    const bool compact = h.flags==0x23 || h.flags==0x2b;
    if (!compact && h.flags!=0x10 && h.flags!=0x12 && h.flags!=0x13) {
        if ((h.flags & 0xfc)==0x14 || (h.flags & 0xfc)==0x24) pending.unsupported = true;
        return lost();
    }
    const size_t end = offset + du.size()-16;
    if (h.delta>450000 || end>h.size || (end<h.size && du.size()!=8*121))
        return lost();
    if (!offset) {
        if (!rap && (!synced || !partial.empty() || h.epoch!=header.epoch ||
                     h.sequence!=uint16_t(header.sequence+1))) return lost();
        partial.clear();
        header=h;
        first=frame;
    } else if (partial.size()!=offset || h.sequence!=header.sequence ||
               h.flags!=header.flags || h.epoch!=header.epoch || h.delta!=header.delta ||
               h.size!=header.size || h.crc!=header.crc) {
        return lost();
    }
    partial.insert(partial.end(),du.begin()+16,du.end());
    if (end<h.size) return;
    if (crc32(0,partial.data(),header.size)!=header.crc) return lost();
    if (compact) {
        const unsigned n = h.sequence;
        static constexpr unsigned counts[] = {16,20,25,30,50,60};
        if (!std::binary_search(std::begin(counts),std::end(counts),n) ||
            h.delta!=180000 || 2*n>=partial.size()) return lost();
        // Validate the entire directory before publishing even the IDR.
        size_t endOfData = 2*n;
        unsigned coded = 0;
        for (unsigned i=0; i<n; ++i) {
            const unsigned length = get16(partial.data()+2*i);
            // A compact HEVC interval can end with held picture positions.
            // Never accept an absent IDR or a hole in a prediction chain.
            if (!length) {
                if (!i || h.flags!=0x2b) return lost();
                continue;
            }
            if (i!=coded) return lost();
            ++coded;
            endOfData += length;
        }
        if (endOfData!=partial.size()) return lost();
        if (pending.units.size()+coded>maxQueuedUnits) {
            pending.units.clear();
            ++pending.generation;
        }
        const Codec codec = h.flags==0x2b ? Codec::HEVC : Codec::VVC;
        auto it = partial.begin()+2*n;
        for (unsigned i=0; i<coded; ++i) {
            const auto next = it+get16(partial.data()+2*i);
            enqueue({first,h.delta+i*(180000/n),i==0,{it,next},codec});
            it = next;
        }
        compactBytes = h.size-2*n;
        age = 0;
        partial.clear();
        synced = false; // A legacy continuation cannot follow a packed group.
        return;
    }
    compactBytes.reset();
    payloadBytes.front() += header.size;
    enqueue({first,h.delta,rap,std::move(partial)});
    partial.clear();
}

void Stream::enqueue(AccessUnit unit)
{
    const bool rap = unit.randomAccess;
    previous = latest;
    latest = Timestamp{unit.frame, unit.delta};

    // Do not block reception when the viewer is closed or falling behind.
    if (pending.units.size()>=maxQueuedUnits) {
        trimBacklog(pending.units,rap);
        ++pending.generation;
        if (!rap && pending.units.empty()) return lost();
    }
    pending.unsupported=false;
    pending.units.push_back(std::move(unit));
    synced=true;
}
}
