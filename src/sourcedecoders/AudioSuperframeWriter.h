// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

// ES 201 980 §5.4. The duration changes with the robustness mode, but
// the borders, core CRCs and protection ordering are identical.
namespace drm_audio {
inline int headerBytes(int borders) { return (12*borders+7)/8; }
inline int bitrate(int payload, int frames, int durationMs)
{
    return (payload/frames)*8*1000/(durationMs/frames);
}

template<class Lengths, class CRCs, class Frames, class Put>
int writeSuperframe(int count, int borders, int high, int payload, bool drm,
                    const Lengths& lengths, const CRCs& crc, const Frames& frames, Put put)
{
    if (drm) {
        int position = 0;
        for (int j = 0; j < borders; ++j) {
            position += lengths[j];
            put(position,12);
        }
        if (borders & 1) put(0,4);
    }
    int used = 0;
    for (int j = 0; j < count; ++j) {
        for (int i = 0; i < high; ++i) {
            put(i < lengths[j] ? frames[j][i] : 0,8);
            ++used;
        }
        if (drm) put(crc[j],8);
    }
    for (int j = 0; j < count; ++j)
        for (int i = high; i < lengths[j] && used < payload; ++i, ++used)
            put(frames[j][i],8);
    return used;
}
}
