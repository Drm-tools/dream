// SPDX-License-Identifier: GPL-2.0-or-later
#include "../src/MSC/aacsuperframe.h"
#include <cassert>

int main()
{
    CAudioParam audio;
    // Both historical Opus encodings from the DRM test recordings.
    for (uint8_t coding : {0xc0, 0x07}) {
        audio.setFromType9Bytes({coding, 0x80});
        assert(audio.eAudioCoding == CAudioParam::AC_OPUS && audio.bTextflag);
    }

    AACSuperFrame frames;
    // Twenty 12-bit borders, twenty CRCs, 20 two-byte packets and padding.
    frames.init(audio, RM_ROBUSTNESS_MODE_B, 0, 94);
    assert(frames.getNumFrames() == 20 && frames.getSuperFrameDurationMilliseconds() == 400);
    CVectorEx<_BINARY> bits;
    bits.Init(94 * 8, 0);
    for (unsigned end = 2; end <= 40; end += 2)
        bits.Enqueue(end, 12);
    for (unsigned n = 0; n < 20; ++n)
        bits.Enqueue(n, 8);
    for (unsigned n = 0; n < 20; ++n)
        bits.Enqueue(0xaa00 + n, 16);
    bits.ResetBitAccess();
    assert(frames.parse(bits));
    for (unsigned n = 0; n < 20; ++n) {
        std::vector<uint8_t> frame;
        uint8_t crc;
        frames.getFrame(frame, crc, n);
        assert(crc == n && frame.size() == 2 && frame[0] == 0xaa && frame[1] == n);
    }
    bits.ResetBitAccess();
    bits.Enqueue(45, 12); // beyond the available payload
    bits.ResetBitAccess();
    assert(!frames.parse(bits));
    frames.init(audio, RM_ROBUSTNESS_MODE_B, 0, 48);
    bits.ResetBitAccess();
    assert(!frames.parse(bits));

    // A real USAC configuration must still select xHE-AAC.
    audio.setFromType9Bytes({0xc0, 0x80, 0x12, 0x34});
    assert(audio.eAudioCoding == CAudioParam::AC_xHE_AAC);
    assert(audio.xHE_AAC_config.size() == 2);
    audio.setFromType9Bytes({0xc0, 0x80});
    assert(audio.eAudioCoding == CAudioParam::AC_OPUS && audio.xHE_AAC_config.empty());
}
