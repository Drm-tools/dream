// SPDX-License-Identifier: GPL-2.0-or-later
#include "../src/sourcedecoders/reverb.h"
#include <cassert>

int main()
{
    Reverb reverb;
    CVector<_REAL> left(8, 1.0), right(8, -1.0);
    for (bool enabled : {false, true}) {
        reverb.Init(48000, enabled);
        left.Reset(1.0);
        right.Reset(-1.0);
        assert(reverb.apply(true, false, left, right) == RX_OK);
        assert(left[0] == 0 && right[0] == 0);
        assert(reverb.apply(false, false, left, right) == DATA_ERROR);
        assert(left[0] == 1 && right[0] == -1);
        assert(reverb.apply(false, false, left, right) == CRC_ERROR);
        assert(left[0] == 0 && right[0] == 0);

        // A service restart must forget both the last block and the fade.
        reverb.Init(48000, enabled);
        assert(reverb.apply(false, false, left, right) == DATA_ERROR);
        assert(left[0] == 0 && right[0] == 0);
    }

    // Only the samples present on both channels can enter the delay line.
    reverb.Init(48000, false);
    left.Init(8, 1.0);
    right.Init(4, -1.0);
    assert(reverb.apply(true, false, left, right) == RX_OK);
    right.Init(8, -1.0);
    assert(reverb.apply(true, false, left, right) == RX_OK);
    assert(left[0] == 0 && right[0] == 0);
}
