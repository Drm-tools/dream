// SPDX-License-Identifier: GPL-2.0-or-later
#include "../src/AMDemodulation.h"
#include <cassert>
#include <cmath>

int main()
{
    const int rate = 48000, size = 1280;
    CFreqOffsAcq acq;
    acq.Init(size);
    CVector<_COMPLEX> input;
    input.Init(size, 0);
    const CReal guard = AMSS_IF_FILTER_BW / (2 * rate);
    acq.Start(0, guard);
    for (int i = 0; i <= NUM_BLOCKS_CARR_ACQUISITION; ++i)
        assert(!acq.Run(input, false));

    // BBCWS648.flac has stronger 150 Hz hum than its wanted carrier.
    // Exercise both halves of the spectrum and a different IF as well.
    for (int carrier : {12000, 6000}) {
        acq.Start(0, guard);
        for (int block = 0; block <= NUM_BLOCKS_CARR_ACQUISITION; ++block) {
            for (int i = 0; i < size; ++i) {
                const double phase = 2 * crPi * (block * size + i) / rate;
                input[i] = std::cos(carrier * phase) + 2 * std::cos(150 * phase)
                         + 3 * std::cos((rate / 2 - 150) * phase);
            }
            assert(acq.Run(input, false) == (block == NUM_BLOCKS_CARR_ACQUISITION));
        }
        assert(std::abs(acq.GetCurResult() * rate - carrier) < 0.1);
    }

    // A user can still explicitly select a carrier near DC.
    acq.Start(150.0 / (rate / 2));
    for (int i = 0; i <= NUM_BLOCKS_CARR_ACQUISITION; ++i)
        acq.Run(input, false);
    assert(std::abs(acq.GetCurResult() * rate - 150) < 0.1);

    // A real projection would fold the negative-frequency carrier onto
    // the positive one. Test both automatic and user-directed searches.
    for (double center : {0.0, -0.5, 0.5}) {
        acq.Start(center, guard);
        for (int block = 0; block <= NUM_BLOCKS_CARR_ACQUISITION; ++block) {
            for (int i = 0; i < size; ++i) {
                const double phase = 2 * crPi * (block * size + i) / rate;
                input[i] = std::polar(2.0, -12000 * phase) + std::polar(1.0, 12000 * phase);
            }
            assert(acq.Run(input, true) == (block == NUM_BLOCKS_CARR_ACQUISITION));
        }
        const int expected = center > 0 ? 12000 : -12000;
        assert(std::abs(acq.GetCurResult() * rate - expected) < 0.1);
    }
}
