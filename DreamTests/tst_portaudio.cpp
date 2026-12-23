// SPDX-License-Identifier: GPL-2.0-or-later
#include "../src/sound/drm_portaudio.h"
#include <algorithm>
#include <cassert>

// Capture Dream's real playback callback without opening an audio device.
static PaStreamCallback* playback;
static void* context;
extern "C" {
PaError Pa_Initialize() { return paNoError; }
PaError Pa_Terminate() { return paNoError; }
PaDeviceIndex Pa_GetDeviceCount() { return 0; }
PaHostApiIndex Pa_GetHostApiCount() { return 0; }
PaDeviceIndex Pa_GetDefaultOutputDevice() { return 0; }
PaError Pa_OpenStream(PaStream** stream, const PaStreamParameters*, const PaStreamParameters*,
                      double, unsigned long, PaStreamFlags, PaStreamCallback* cb, void* data)
{
    playback = cb;
    context = data;
    *stream = data;
    return paNoError;
}
const PaStreamInfo* Pa_GetStreamInfo(PaStream*) { static PaStreamInfo info{}; return &info; }
PaError Pa_AbortStream(PaStream*) { return paNoError; }
PaError Pa_CloseStream(PaStream*) { return paNoError; }
}

int main()
{
    CPaCommon output(false);
    output.Init(48000, 512, false);
    assert(playback);
    short samples[512], buffer[512];
    // Reuse a host buffer as sync disappears, then returns.
    for (int count : {512, 64, 0, 0, 512}) {
        std::fill_n(samples, 512, short(1000 + count));
        const long bytes = count * sizeof(short);
        assert(PaUtil_WriteRingBuffer(&output.ringBuffer, samples, bytes) == bytes);
        assert(playback(nullptr, buffer, 256, nullptr, 0, context) == paContinue);
        assert(std::equal(samples, samples + count, buffer));
        assert(std::all_of(buffer + count, buffer + 512, [](short s) { return s == 0; }));
    }
}
