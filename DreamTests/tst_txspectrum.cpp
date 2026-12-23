// SPDX-License-Identifier: GPL-2.0-or-later
#include "../src/sound/TxSpectrum.h"
#include <cassert>
#include <cmath>
#include <iostream>

int main()
{
    TxSpectrumTap tap;
    TxSpectrum spectrum;
    const double rf = 145300000, offset = 6000;
    // With no display request the writer must ignore the input.
    const float idle[] = {1, 0};
    tap.begin(48000, rf, rf);
    for (int i = 0; i < 1024; ++i)
        tap.capture(idle, 1, 1);
    assert(!tap.ready());
    for (double rate : {1e6, 8e6}) {
        tap.begin(rate, rf - offset, rf);
        tap.request();
        const size_t n = rate == 1e6 ? 32768 : 262144;
        std::vector<float> samples(2*n);
        const double binHz = rate / n;
        // Two equal tones, one on each side of the LO.
        for (size_t i = 0; i < n; ++i) {
            const double phase = 2 * std::acos(-1.0) * i / n;
            samples[2*i] = float(.25 * (cos(256*phase) + cos(64*phase)));
            samples[2*i+1] = float(.25 * (sin(256*phase) - sin(64*phase)));
        }
        tap.capture(samples.data(), 115, 1);
        assert(!tap.ready());
        tap.request(); // display refresh while the writer is still filling
        tap.capture(samples.data() + 230, n - 115, 1);
        const auto* frame = tap.ready();
        assert(frame && frame->count == n);
        // A slow reader owns the completed frame until it requests another one.
        std::fill(samples.begin(), samples.end(), 0);
        tap.capture(samples.data(), n, 1);
        spectrum.analyze(*frame);
        assert(spectrum.binHz == binHz);
        assert(spectrum.firstHz + n/2 * binHz == -offset);
        assert(std::abs(spectrum.dbfs[n/2+256] + 12.0412) < .001);
        assert(std::abs(spectrum.dbfs[n/2-64] + 12.0412) < .001);
        assert(std::abs(spectrum.peakDb + 6.0206) < .001);
        assert(spectrum.occupiedHz == 323 * binHz); // includes Hann side bins
    }

    // A restart in mid-snapshot must discard the preceding session's data.
    tap.request();
    std::vector<short> iq(2048, 32000);
    tap.capture(iq.data(), 500, 1.0f/32768);
    tap.begin(48000, rf, rf);
    std::fill(iq.begin(), iq.end(), 0);
    tap.capture(iq.data(), 1024, 1.0f/32768);
    assert(tap.ready() && tap.ready()->session == tap.session);
    spectrum.analyze(*tap.ready());
    assert(spectrum.occupiedHz == 0 && std::isfinite(spectrum.peakDb));
    std::cout << "TX spectrum tests passed" << std::endl;
}
