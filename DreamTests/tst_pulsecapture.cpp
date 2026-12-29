// SPDX-License-Identifier: GPL-2.0-or-later
#include "../src/sound/drm_pulseaudio.h"
#include <algorithm>
#include <cassert>

// Exercise the capture loop with a scripted PulseAudio stream. A nonempty
// hole stays at the read position until the consumer explicitly drops it.
static int fragment, waits;
static bool updating;
static const short input[] = {1, 2, 3, 4, 5, 6};
extern "C" {
pa_operation* pa_stream_update_timing_info(pa_stream* s, pa_stream_success_cb_t, void*)
{
    updating = true;
    return reinterpret_cast<pa_operation*>(s);
}
pa_operation_state_t pa_operation_get_state(const pa_operation*) { return PA_OPERATION_DONE; }
void pa_operation_unref(pa_operation*) { updating = false; }
const pa_timing_info* pa_stream_get_timing_info(pa_stream*)
{
    static pa_timing_info timing{};
    return &timing;
}
int pa_stream_peek(pa_stream*, const void** data, size_t* bytes)
{
    assert(fragment < 3);
    *data = fragment == 1 ? nullptr : input;
    *bytes = fragment == 1 ? 12 * sizeof(short) : sizeof(input);
    if (!waits) {
        *data = nullptr;
        *bytes = 0;
    }
    return 0;
}
int pa_mainloop_iterate(pa_mainloop*, int, int*)
{
    if (updating) return 0;
    ++waits;
    assert(waits == 1); // Only a genuinely empty stream needs to wait.
    return 0;
}
int pa_stream_drop(pa_stream*) { ++fragment; return 0; }
}

class Capture : public CSoundInPulse
{
public:
    Capture() { pa_s = reinterpret_cast<pa_stream*>(this); }
    ~Capture() { pa_s = nullptr; }
    using CSoundInPulse::Read_HW;
};

int main()
{
    Capture capture;
    short buffer[24];
    std::fill_n(buffer, 24, short(-1));
    for (int i = 0; i < 24; i += 4)
        assert(capture.Read_HW(buffer + i, 4) == 4);
    assert(fragment == 3 && waits == 1);
    assert(std::equal(input, input + 6, buffer));
    assert(std::all_of(buffer + 6, buffer + 18, [](short s) { return s == 0; }));
    assert(std::equal(input, input + 6, buffer + 18));
}
