// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "Resample.h"
#include <deque>

// Both sources supply one latency measurement per 400 ms DRM frame. The
// correction is an output/input ratio offset, so a growing queue needs less.
class CTxClock
{
public:
    void Update(_REAL seconds);
    _REAL RateOffset() const { return offset; }
    bool Latency(_REAL& now, _REAL& average) const {
        now = latency;
        average = filtered;
        return started;
    }
    _REAL Target() const { return target; }
    bool Locked() const { return locked; }

private:
    bool started = false, locked = false;
    int frames = 0;
    _REAL latency = 0, filtered = 0, target = 0, previous = 0;
    _REAL integral = 0, offset = 0;
};

// One phase history per channel, one common ratio. Push fixed-size input
// blocks and read complete interleaved stereo (audio or I/Q) frames.
class CTxStereoResampler
{
public:
    void Init(int blockSamples);
    template<typename T>
    void Push(const CVector<T>& block, _REAL offset) {
        for (int i = 0; i < inL.Size(); ++i) {
            inL[i] = block[2 * i];
            inR[i] = block[2 * i + 1];
        }
        Resample(offset);
    }
    bool Pop(CVector<short>& frame);
    bool Pop(CVector<float>& frame);
    size_t Samples() const { return fifo.size(); }
    void Discard(size_t count);

private:
    CResample left, right;
    CVector<_REAL> inL, inR, outL, outR;
    // Retain the interpolated samples until the destination format is known.
    std::deque<_REAL> fifo;
    void Resample(_REAL offset);
};
