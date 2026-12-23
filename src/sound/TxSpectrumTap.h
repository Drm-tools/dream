// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <memory>

// One display reader, one SDR writer. The reader lends the writer a buffer
// for one contiguous snapshot. An absent or slow display never stalls TX.
class TxSpectrumTap {
public:
    struct Frame {
        std::unique_ptr<float[]> iq;
        size_t count = 0;
        unsigned session = 0;
        double rate = 0, lo = 0, reference = 0;
    };

    // Display thread only. The returned samples remain valid until request().
    const Frame* ready() const { return state.load() == Ready ? &frame : nullptr; }
    void request()
    {
        if (state.load() == Filling)
            return;
        if (!frame.iq)
            frame.iq.reset(new float[2 * maxSamples]);
        filled = 0;
        state.store(Filling);
    }

    // Called at stream setup, before starting the new writer.
    void begin(double rate, double lo, double reference)
    {
        sampleRate = rate;
        tuned = lo;
        rf = reference;
        fullScale = false;
        ++session;
    }

    template<class T>
    void capture(const T* iq, size_t count, float scale)
    {
        if (state.load() != Filling)
            return;
        if (!filled || frame.session != session.load()) {
            filled = 0;
            frame.session = session.load();
            frame.rate = sampleRate;
            frame.lo = tuned;
            frame.reference = rf;
            // Aim for <= 50 Hz bin spacing, bounded even at high SDR rates.
            frame.count = 1024;
            while (frame.count < maxSamples && frame.count * 50 < sampleRate)
                frame.count *= 2;
        }
        count = std::min(count, frame.count - filled);
        for (size_t i = 0; i < 2 * count; ++i)
            frame.iq[2 * filled + i] = iq[i] * scale;
        filled += count;
        if (filled == frame.count)
            state.store(Ready);
    }

    std::atomic<unsigned> session{0};
    std::atomic<bool> fullScale{false};

private:
    static constexpr size_t maxSamples = 262144;
    enum State { Idle, Filling, Ready };
    std::atomic<State> state{Idle};
    Frame frame;
    size_t filled = 0;
    double sampleRate = 0, tuned = 0, rf = 0;
};
