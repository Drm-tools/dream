// SPDX-License-Identifier: GPL-2.0-or-later
#include "VideoStream.h"
#include <algorithm>
#include <iterator>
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
    first = 0;
    age = 0;
    framesSeen = 0;
    compactBytes.reset();
    pending.unsupported = false;
    pending.units.clear();
    ++pending.generation;
}

std::optional<double> Stream::bitrateKbps(bool modeE) const
{
    // Two seconds of 100 ms (Mode E) or 400 ms (DRM30) logical frames.
    const size_t count = modeE ? 20 : 5;
    if (framesSeen < count || pending.unsupported) return std::nullopt;
    // Packed sequences complete in different logical frames. Report the last
    // complete two-second sample, allowing one interval of arrival jitter.
    if (compactBytes) return age < 2*count ? *compactBytes * 8.0 / 2000 : 0.;
    return 0.;
}

double Stream::frameRate(bool modeE) const
{
    // Use consecutive presentation times. Several pictures can arrive in a
    // single MSC frame and the last logical frame may contain only padding.
    if (age >= (modeE ? 40u : 10u) || !previous || !latest || latest->frame < previous->frame) return 0;
    const auto frames = latest->frame - previous->frame;
    const int64_t ticks = int64_t(frames) * (modeE ? 9000 : 36000)
                        + latest->delta - previous->delta;
    return ticks >= 3000 && ticks <= 11250 ? 90000.0 / double(ticks) : 0;
}

Stream::Status Stream::lost()
{
    lag.reset();
    partial.clear();
    stride = 0;
    previous.reset();
    latest.reset();
    return Invalid;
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

Stream::Status Stream::push(const std::vector<uint8_t>& field, uint64_t frame, bool modeE)
{
    lag.reset();
    if (age < 40) ++age;
    if (framesSeen < 20) ++framesSeen;
    if (field.size() <= 16 || field.size() > 4095) return lost();
    if (field.front() == 0) {
        if (!partial.empty() || !std::all_of(field.begin(),field.end(),[](uint8_t b){return b==0;}))
            return lost();
        return Pending;
    }
    const auto* p = field.data();
    const Header h{p[0],p[1],get16(p+2),get32(p+4),get16(p+8),get32(p+12)};
    const uint16_t offset = get16(p+10);
    const bool marked = h.flags & 0x40;
    const unsigned format = h.flags & ~0x40u;
    if (format!=0x23 && format!=0x2b) {
        if ((h.flags & 0xfc)==0x24) pending.unsupported = true;
        return lost();
    }
    const size_t capacity = field.size()-16;
    // DRTV 001, clauses 6.2 and 8.1. The transmitter's optional guard
    // is not signalled. Only the complete two-second interval is known.
    const size_t fields = modeE ? 20 : 5;
    const unsigned n = h.sequence;
    static constexpr unsigned counts[] = {16,20,25,30,50,60};
    if (h.size > fields * capacity || 2*n >= h.size ||
        !std::binary_search(std::begin(counts), std::end(counts), n))
        return lost();
    if (offset >= h.size || offset % capacity || (marked ? h.delta>96000 : h.delta!=180000)) return lost();
    if (!offset) {
        partial.clear();
        if (marked) lag=h.delta;
        header=h;
        first=frame;
        stride=capacity;
    } else if (partial.size()!=offset || capacity!=stride || frame!=first+offset/capacity ||
               h.sequence!=header.sequence || h.flags!=header.flags || h.epoch!=header.epoch ||
               h.delta!=header.delta || h.size!=header.size || h.crc!=header.crc) {
        return lost();
    }
    const auto last = field.begin()+16+std::min<size_t>(capacity,h.size-offset);
    if (!std::all_of(last,field.end(),[](uint8_t b){return b==0;})) return lost();
    partial.insert(partial.end(),field.begin()+16,last);
    if (partial.size()<h.size) return Pending;
    if (crc32(0,partial.data(),header.size)!=header.crc) return lost();
    // Validate the entire directory before publishing even the IDR.
    size_t endOfData = 2*n;
    unsigned coded = 0;
    for (unsigned i=0; i<n; ++i) {
        const unsigned length = get16(partial.data()+2*i);
        // A compact HEVC interval can end with held picture positions.
        // Never accept an absent IDR or a hole in a prediction chain.
        if (!length) {
            if (!i || format!=0x2b) return lost();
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
    const Codec codec = format==0x2b ? Codec::HEVC : Codec::VVC;
    auto it = partial.begin()+2*n;
    for (unsigned i=0; i<coded; ++i) {
        const auto next = it+get16(partial.data()+2*i);
        previous = latest;
        latest = Timestamp{first,180000u+i*(180000/n)};
        pending.units.push_back({first,latest->delta,i==0,{it,next},codec});
        it = next;
    }
    compactBytes = h.size-2*n;
    age = 0;
    partial.clear();
    pending.unsupported=false;
    return Complete;
}
}
