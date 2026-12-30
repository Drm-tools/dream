// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <chrono>
#include <cstdint>
#include <optional>

namespace playout {
using Clock = std::chrono::steady_clock;
using Time = Clock::time_point;
using Ticks = std::chrono::duration<int64_t, std::ratio<1,90000>>;

// Optional capability of the audio output. Query on the audio producer
// thread, after a write. The end includes software and device buffering.
struct TimedOutput {
    virtual ~TimedOutput() = default;
    virtual std::optional<Time> queuedUntil() = 0;
};

struct Anchor {
    uint64_t endPts;
    Time endTime;

    // Never extrapolate beyond the last submitted programme sample.
    uint64_t position(Time now) const {
        if (now >= endTime) return endPts;
        const auto remaining = uint64_t(std::chrono::duration_cast<Ticks>(endTime-now).count());
        return remaining < endPts ? endPts-remaining : 0;
    }
};

// The logical frame counter is one-based. Codec and concealment delays
// shift content in the PCM buffer. Encoder priming belongs to the sender.
inline Anchor audioEnd(uint64_t frame, uint64_t frameTicks, Time end,
                       unsigned delaySamples, unsigned sampleRate)
{
    const auto pts = (frame+1)*frameTicks;
    const auto delay = (uint64_t(delaySamples)*90000+sampleRate/2)/sampleRate;
    return {pts > delay ? pts-delay : 0, end};
}

// USAC frames do not divide the superframe duration. An offset-zero
// video field references the end of its first audio superframe. Between
// references advance only by decoded PCM. Device writes may split or combine these blocks.
class XheClock {
    uint64_t next = 0;
    int64_t samples = 0;
    bool started = false;
public:
    void reference(uint64_t frame, bool modeE, unsigned lag)
    {
        next = frame+(modeE ? 1 : 0);
        samples = int64_t((next+1)*(modeE ? 4800 : 19200))-lag;
        started = false;
    }

    void decoded(uint64_t frame, bool modeE, unsigned count, unsigned rate)
    {
        if (!next || frame != next || !count || rate != 48000) {
            next = 0;
            started = false;
            return;
        }
        next += modeE ? 2 : 1;
        if (started) samples += count;
        started = true;
    }

    std::optional<Anchor> queued(Time end, unsigned delay) const
    {
        if (!started) return std::nullopt;
        const auto pts = samples-int64_t(delay);
        if (pts < 0) return std::nullopt;
        return Anchor{(uint64_t(pts)*90000+24000)/48000,end};
    }
};
}
