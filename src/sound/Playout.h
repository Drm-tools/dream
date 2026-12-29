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
}
