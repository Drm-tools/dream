// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "Waveform.h"

namespace modee {
// Immutable once handed to the UI. No pointers into the receiver's working grid.
struct Evaluation {
    std::array<double,N> spectrum{}, psd{};
    std::array<double,Carriers> carrierMER{};
    std::vector<std::complex<float>> fac, sdc, msc;
    double snr = NAN, mer = NAN, wmer = NAN;
    int services = -1;
    bool robustSDC = false, sdcOK = false, haveMux = false;

    // Decision-directed MER. Use the same normalized axes as Channel.cpp.
    struct Errors {
        double signal = 0, error = 0;
        void add(double power, double residual, double weight = 1)
        {
            signal += weight*power;
            error += weight*residual;
        }
        double db() const
        {
            return signal > 0 ? 10*std::log10(signal/std::max(error,signal*1e-12)) : NAN;
        }
    };

    static double axis(double x, bool qam16)
    {
        if (!qam16) return std::copysign(1/std::sqrt(2.),x);
        return std::copysign((std::abs(x) > 2/std::sqrt(10.) ? 3 : 1)/std::sqrt(10.),x);
    }

    void measure(const std::vector<std::array<Cell,Carriers>>& grid, int frame, bool qam16)
    {
        Errors all, weighted;
        std::array<Errors,Carriers> carriers{};
        msc.reserve(MuxCells);
        for (int s = 0; s < Symbols; ++s) {
            for (int k = -Edge; k <= Edge; ++k) {
                if (reference(frame,s,k)) continue;
                const auto& c = grid[s][k+Edge];
                if (!(c.weight > 0)) continue;
                if (facCell(s,k)) fac.push_back(c.value);
                else if (frame == 0 && s < 5) sdc.push_back(c.value);
                else {
                    msc.push_back(c.value);
                    const IQ ideal(axis(c.value.real(),qam16),axis(c.value.imag(),qam16));
                    const double power = std::norm(ideal);
                    const double residual = std::norm(IQ(c.value)-ideal);
                    all.add(power,residual);
                    weighted.add(power,residual,c.weight);
                    carriers[k+Edge].add(power,residual,c.weight);
                }
            }
        }
        mer = all.db();
        wmer = weighted.db();
        for (int i = 0; i < Carriers; ++i) carrierMER[i] = carriers[i].db();
    }
};
}
