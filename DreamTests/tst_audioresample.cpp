// SPDX-License-Identifier: GPL-2.0-or-later
#include "../src/resample/caudioresample.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <iostream>
#include <limits>

namespace {
const double pi = 3.14159265358979323846;

// Distance of everything else from a sine of a known frequency, in dB.
double quality(const std::vector<double>& out, double frequency)
{
    const size_t first = out.size() / 4, count = out.size() / 2;
    double cc = 0, cs = 0, ss = 0, yc = 0, ys = 0, yy = 0;
    for (size_t i = first; i < first + count; ++i) {
        const double c = std::cos(2 * pi * frequency * i), s = std::sin(2 * pi * frequency * i);
        cc += c * c; cs += c * s; ss += s * s;
        yc += out[i] * c; ys += out[i] * s; yy += out[i] * out[i];
    }
    const double d = cc * ss - cs * cs;
    const double signal = ((yc * ss - ys * cs) * yc + (ys * cc - yc * cs) * ys) / d;
    return 10 * std::log10(signal / std::max(yy - signal, 1e-9 * signal));
}

double power(const std::vector<double>& out)
{
    double sum = 0;
    for (size_t i = out.size() / 4; i < out.size() * 3 / 4; ++i)
        sum += out[i] * out[i];
    return sum / (out.size() / 2);
}

std::vector<double> run(CAudioResample& resampler, int blockOut, double frequency, int blocks)
{
    CVector<_REAL> in(resampler.GetMaxInputSize()), block(blockOut);
    std::vector<double> out;
    long time = 0;
    for (int b = 0; b < blocks; ++b) {
        const int needed = resampler.GetFreeInputSize();
        assert(needed <= in.Size());
        for (int i = 0; i < needed; ++i)
            in[i] = 10000 * std::sin(2 * pi * frequency * time++);
        resampler.Resample(in, block);
        out.insert(out.end(), block.begin(), block.end());
    }
    return out;
}
}

int main()
{
    // Recordings: whole blocks out, whatever number of samples that needs.
    for (int rateIn : {8000, 11025, 16000, 22050, 32000, 44100, 88200, 96000})
        for (int rateOut : {48000, 96000})
            for (int block : {640, 480, 400}) { // half a symbol in modes A and B, C, D
                if (rateIn == rateOut)
                    continue;
                CAudioResample resampler;
                resampler.Init(block, rateIn, rateOut);
                const double tone = 0.25 * std::min(rateIn, rateOut);
                const double db = quality(run(resampler, block, tone / rateIn, 200), tone / rateOut);
                if (db < 75)
                    std::cerr << rateIn << " to " << rateOut << ", " << block << ": " << db << " dB" << std::endl;
                assert(db >= 75);
            }

    // The number of samples taken from a recording must not drift.
    for (int block : {640, 480, 400}) {
        CAudioResample resampler;
        resampler.Init(block, 44100, 48000);
        CVector<_REAL> in(resampler.GetMaxInputSize(), 0.0), out(block);
        int total = 0;
        for (int b = 0; b < 200; ++b) {
            const int needed = resampler.GetFreeInputSize();
            if (block == 480)
                assert(needed == 441);
            if (block == 400)
                assert(needed == (b % 2 == 0 ? 367 : 368));
            total += needed;
            resampler.Resample(in, out);
        }
        assert(total == (block == 640 ? 117600 : block == 480 ? 88200 : 73500));
    }

    // Encoder: what does not fit into the new rate must not fold back.
    for (double tone : {13000., 15000., 20000.}) {
        CAudioResample resampler;
        resampler.Init(19200, 0.5);
        assert(resampler.GetFreeInputSize() == 19200);
        assert(power(run(resampler, 9600, tone / 48000, 10)) < 5e7 * 1e-7);
    }

    // Decoder: constant input gives the same constant.
    {
        CAudioResample resampler;
        resampler.Init(960, 2.0);
        CVector<_REAL> in(960, 1.0), out(1920, 0.0);
        for (int i = 0; i < 3; ++i)
            resampler.Resample(in, out);
        for (double x : out)
            assert(std::fabs(x - 1) < 1e-9);
        resampler.Reset();
        in.Reset(0.0);
        resampler.Resample(in, out);
        for (double x : out)
            assert(x == 0);
    }

    // Same rate: only a copy. Unknown rate or size: nothing to do, no crash.
    {
        CAudioResample resampler;
        CVector<_REAL> in(4), out(4, 0.0);
        for (int i = 0; i < 4; ++i)
            in[i] = i;
        resampler.Init(4, 1.0);
        resampler.Resample(in, out);
        assert(std::equal(in.begin(), in.end(), out.begin()));
        resampler.Init(0, std::numeric_limits<double>::infinity());
        resampler.Resample(in, out);
        resampler.Init(4, std::numeric_limits<double>::infinity());
        resampler.Resample(in, out);
        assert(resampler.GetMaxInputSize() == 0);
    }

    // Fixed output size with an unknown rate: a copy, as with equal rates.
    for (int rateIn : {0, -1, 48000})
        for (int rateOut : {0, 48000}) {
            CAudioResample resampler;
            resampler.Init(640, rateIn, rateOut);
            assert(resampler.GetFreeInputSize() == 640);
            assert(resampler.GetMaxInputSize() == 640);
            CVector<_REAL> in(640), out(640, 0.0);
            for (int i = 0; i < 640; ++i)
                in[i] = i;
            resampler.Resample(in, out);
            assert(std::equal(in.begin(), in.end(), out.begin()));
        }
    std::cout << "Audio resampler tests passed" << std::endl;
}
