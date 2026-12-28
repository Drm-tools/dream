// SPDX-License-Identifier: GPL-2.0-or-later
#include "../src/sound/TxAudioCapture.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <iostream>

// Only the fake sound card sees this opaque argument.
class CParameter {};

namespace {
// Run an hour on the output clock without sleeping. The input delivers
// complete 20 ms chunks, sometimes a chunk early or late.
void simulate(double ppm)
{
    CTxClock clock;
    double available = 0.4, produced = 0, sum = 0;
    int delivered = 0;
    for (int i = 0; i < 9000; ++i) {
        produced += 20 * (1 + ppm * 1e-6);
        const int chunks = int(produced) - (i % 7 == 0 ? 1 : 0);
        const double before = clock.RateOffset();
        available += (chunks - delivered) * 0.02 * (1 + before) - 0.4;
        delivered = chunks;
        assert(available > 0.1 && available < 0.7);
        clock.Update(available);
        assert(std::abs(clock.RateOffset()) <= 0.002);
        assert(std::abs(clock.RateOffset() - before) <= 5.00001e-6);
        if (i < 50) assert(clock.RateOffset() == 0);
        if (i >= 8000) sum += clock.RateOffset();
    }
    const double mean = 1e6 * sum / 1000;
    std::cout << ppm << " ppm input, " << mean << " ppm correction" << std::endl;
    assert(clock.Locked());
    assert(std::abs(mean + ppm) < 3);
}

void resample(int n, double offset)
{
    CTxStereoResampler resampler;
    resampler.Init(2 * n);
    CVector<short> input(2 * n), output(38400);
    for (int i = 0; i < n; ++i) {
        input[2*i] = short(12000 * std::sin(i * 0.1));
        input[2*i+1] = -input[2*i];
    }
    size_t count = 0;
    for (int i = 0; i < 192000/n; ++i) {
        resampler.Push(input, offset);
        while (resampler.Pop(output)) {
            count += output.size();
            int peak = 0;
            for (int j = 0; j < output.Size(); j += 2) {
                assert(output[j] == -output[j+1]);
                peak = std::max(peak, std::abs(int(output[j])));
            }
            assert(peak > 10000);
        }
    }
    assert(std::abs((count + resampler.Samples()) / 2.0 - 192000 * (1 + offset)) < 1.01);
    resampler.Init(2 * n);
    assert(!resampler.Samples());
}

// MDI clock correction must retain fractional I/Q even when the frame
// is reused as the destination and the ratio straddles a block boundary.
void resampleIQ(double offset)
{
    CTxStereoResampler resampler;
    CVector<float> frame(38400);
    resampler.Init(frame.Size());
    const float level = 0.25f / 32768;
    int frames = 0;
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < frame.Size(); j += 2) {
            frame[j] = level;
            frame[j+1] = -level;
        }
        resampler.Push(frame, offset);
        while (resampler.Pop(frame)) {
            ++frames;
            assert(std::abs(frame[2000] - level) < level * 0.01f);
            assert(frame[2000] == -frame[2001]);
        }
    }
    assert(frames >= 2);
}

// Supply precisely four frames at startup. Pause and resume the capture
// independently of the consumer without relying on wall-clock timing.
class Input : public CSoundInInterface
{
public:
    bool Init(int rate, int size, bool blocking) override {
        assert(rate == 48000 && size == 1920 && blocking);
        return true;
    }
    bool Read(CVector<short>& samples, CParameter&) override {
        std::unique_lock<std::mutex> lock(mutex);
        ++reads;
        cv.notify_one();
        cv.wait(lock, [this] { return reads <= limit || Interrupted(); });
        if (Interrupted()) return true;
        assert(samples.Size() == 1920);
        samples.Reset(1000);
        return false;
    }
    void Supply(int n) {
        std::unique_lock<std::mutex> lock(mutex);
        limit += n;
        cv.notify_one();
        assert(cv.wait_for(lock, std::chrono::seconds(3), [this] { return reads > limit; }));
    }
    void InterruptRead() override {
        std::lock_guard<std::mutex> lock(mutex);
        CSoundInInterface::InterruptRead();
        cv.notify_one();
    }
    void Close() override {}
    void Enumerate(std::vector<std::string>&, std::vector<std::string>&, std::string&) override {}
    std::string GetItemName() override { return ""; }
    std::string GetVersion() override { return ""; }
    void SetItem(std::string) override {}
    CSoundInInterface* GetItem() override { return this; }
private:
    std::mutex mutex;
    std::condition_variable cv;
    int reads = 0, limit = 0;
};

void capture()
{
    Input input;
    CParameter params;
    SoapyTxLevels status;
    CVector<short> frame(38400);
    {
        CTxAudioCapture capture(input, params, 48000, frame.Size(), status);
        input.Supply(80);
        for (int i = 0; i < 4; ++i) {
            capture.Read(frame);
            assert(frame.back() > 900);
        }
        capture.Read(frame);
        assert(status.audioUnderruns == 1 && status.audioClock);
        assert(std::all_of(frame.begin(), frame.end(), [](short s) { return s == 0; }));
        input.Supply(120);
        capture.Read(frame);
        assert(status.audioOverruns == 1 && frame.back() > 900);
        for (int i = 0; i < 4; ++i)
            capture.Read(frame);
        capture.Read(frame);
        capture.Read(frame);
        bool stopped = false;
        try {
            capture.Read(frame);
        } catch (const CGenErr& e) {
            stopped = e.strError.find("stalled") != std::string::npos;
        }
        assert(stopped);
        // Destruction must interrupt the blocked reader before joining it.
    }
    assert(!status.audioClock && !input.Interrupted());
}

// Check the actual capture thread, feedback sign and fixed-size output.
// One extra or missing chunk per 50 frames represents a 1000 ppm step.
void captureDrift(int direction)
{
    Input input;
    CParameter params;
    SoapyTxLevels status;
    CVector<short> frame(38400);
    CTxAudioCapture capture(input, params, 48000, frame.Size(), status);
    input.Supply(80);
    for (int i = 0; i < 3; ++i)
        capture.Read(frame);
    for (int i = 1; i <= 225; ++i) {
        input.Supply(20 + (i >= 100 && i % 50 == 0 ? direction : 0));
        capture.Read(frame);
        assert(frame.back() > 900);
    }
    assert(status.audioPpm * direction < -100);
    assert(status.audioUnderruns == 0 && status.audioOverruns == 0);
}
}

int main()
{
    for (double ppm : {-500., -100., 0., 100., 500.})
        simulate(ppm);
    for (double offset : {-0.002, 0., 0.002}) {
        resample(960, offset);   // live audio
        resample(19200, offset); // MDI to sound card
        resampleIQ(offset);      // MDI to SDR
    }
    capture();
    captureDrift(1);
    captureDrift(-1);
}
