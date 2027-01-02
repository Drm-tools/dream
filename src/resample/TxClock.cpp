// SPDX-License-Identifier: GPL-2.0-or-later
#include "TxClock.h"
#include <algorithm>
#include <cmath>

void CTxClock::Update(_REAL seconds)
{
    latency = seconds;
    if (!started) {
        filtered = previous = latency;
        started = true;
        return;
    }
    filtered += 0.05 * (latency - filtered);
    // Let downstream buffers fill before learning the remaining latency.
    // Wait 20-60 s, checking for less than 4 ms of movement per 10 s.
    if (!locked) {
        ++frames;
        if (frames % 25 == 0) {
            if ((frames >= 50 && std::fabs(filtered - previous) < 0.004) || frames >= 150) {
                // Leave at least half a frame in reserve even on a fast output.
                target = std::max(filtered, 0.2);
                locked = true;
            }
            previous = filtered;
        }
        if (!locked) {
            target = filtered;
            return;
        }
    }

    // Critically damped PI loop, time constant 667 frames (4.4 minutes).
    // Limit both the correction and its change per frame to suppress jitter.
    const _REAL error = (filtered - target) / 0.4;
    const _REAL limit = 0.002, slew = 5e-6;
    integral = std::max(-limit, std::min(limit, integral + 2.25e-6 * error));
    const _REAL desired = std::max(-limit, std::min(limit, -(0.003 * error + integral)));
    offset = std::max(offset - slew, std::min(offset + slew, desired));
}

void CTxStereoResampler::Init(int blockSamples)
{
    fifo.clear();
    const int n = blockSamples / 2;
    resample.Init(n);
    in.Init(n);
    // At most 0.2% expansion plus rounding at a block boundary.
    out.Init(n + n / 500 + 2);
}

void CTxStereoResampler::Push(const CVector<short>& block, _REAL offset)
{
    for (int i = 0; i < in.Size(); ++i) {
        in[i] = _COMPLEX(block[2 * i], block[2 * i + 1]);
    }
    const int n = resample.Resample(&in, &out, 1 + offset);
    for (int i = 0; i < n; ++i) {
        fifo.push_back(Real2Sample(out[i].real()));
        fifo.push_back(Real2Sample(out[i].imag()));
    }
}

bool CTxStereoResampler::Pop(CVector<short>& frame)
{
    if (fifo.size() < frame.size())
        return false;
    std::copy_n(fifo.begin(), frame.size(), frame.begin());
    Discard(frame.size());
    return true;
}

void CTxStereoResampler::Discard(size_t count)
{
    fifo.erase(fifo.begin(), fifo.begin() + count);
}
