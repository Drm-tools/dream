// SPDX-License-Identifier: GPL-2.0-or-later
#include "TxSpectrum.h"
#include <cmath>

void TxSpectrum::analyze(const TxSpectrumTap::Frame& frame)
{
    const size_t n = frame.count;
    binHz = frame.rate / n;
    // FFT frequencies are relative to the LO. Show zero at the DRM reference.
    firstHz = frame.lo - frame.reference - frame.rate / 2;
    if (window.size() != n) {
        fft.Init(int(n), CFftPlans::FP_FFTPlForw);
        window.resize(n);
        // Periodic Hann normalized by its sum, so a bin-centred unit tone is 0 dBFS.
        for (size_t i = 0; i < n; ++i)
            window[i] = (1 - std::cos(2 * std::acos(-1.0) * i / n)) / n;
    }
    double peak = 0;
    for (size_t i = 0; i < n; ++i) {
        const double re = frame.iq[2*i], im = frame.iq[2*i+1];
        peak = std::max(peak, re*re + im*im);
        fft.pFftwComplexIn[i][0] = re * window[i];
        fft.pFftwComplexIn[i][1] = im * window[i];
    }
    peakDb = 10 * std::log10(std::max(peak, 1e-16));
    fftw_execute(fft.FFTPlForw);

    dbfs.resize(n);
    double total = 0;
    for (size_t i = 0; i < n; ++i) {
        const auto& z = fft.pFftwComplexOut[(i + n/2) % n];
        dbfs[i] = z[0]*z[0] + z[1]*z[1];
        total += dbfs[i];
    }

    // Discard 0.5% of the linear power at each end of the full sampled span.
    const double tail = total * 0.005;
    size_t low = 0, high = n;
    for (double p = 0; low < n && p + dbfs[low] <= tail; ++low)
        p += dbfs[low];
    for (double p = 0; high > low && p + dbfs[high - 1] <= tail; --high)
        p += dbfs[high - 1];
    occupiedHz = (high - low) * binHz;
    for (double& power : dbfs)
        power = 10 * std::log10(std::max(power, 1e-16));
}
