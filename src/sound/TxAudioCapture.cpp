// SPDX-License-Identifier: GPL-2.0-or-later
#include "TxAudioCapture.h"
#include <chrono>
#include <functional>
#include <iostream>

CTxAudioCapture::CTxAudioCapture(CSoundInInterface& input, CParameter& parameters,
                                 int sampleRate, int frameSize, SoapyTxLevels& status)
    : input(input), levels(status), frameSamples(frameSize), chunk(2 * (sampleRate / 50))
{
    // Short blocking reads give a finer measure of occupancy than 400 ms reads.
    audio.Init(chunk.Size());
    input.Init(sampleRate, chunk.Size(), true);
    levels.audioPpm = 0;
    levels.audioUnderruns = 0;
    levels.audioOverruns = 0;
    try {
        worker = std::thread(&CTxAudioCapture::Capture, this, std::ref(parameters));
    } catch (const std::exception& e) {
        throw CGenErr(e.what());
    }
    levels.audioClock = true;
}

CTxAudioCapture::~CTxAudioCapture()
{
    input.InterruptRead();
    worker.join();
    input.ResetInterrupt();
    levels.audioClock = false;
}

void CTxAudioCapture::Capture(CParameter& parameters)
{
    std::string error;
    try {
        unsigned errors = 0;
        while (!input.Interrupted()) {
            const bool bad = input.Read(chunk, parameters);
            if (input.Interrupted() || input.IsEof())
                return;
            if (bad) {
                if (++errors >= 25)
                    throw CGenErr("Audio capture failed repeatedly");
                chunk.Reset(0); // never repeat the preceding buffer
            } else {
                errors = 0;
            }

            std::lock_guard<std::mutex> lock(mutex);
            audio.Push(chunk, clock.RateOffset());
            if (audio.Samples() > 5 * frameSamples) {
                audio.Discard(frameSamples);
                ++levels.audioOverruns;
                clock = CTxClock();
            }
            ready.notify_one();
        }
        return;
    } catch (const CGenErr& e) {
        error = e.strError;
    } catch (const std::string& e) {
        error = e;
    } catch (const std::exception& e) {
        error = e.what();
    } catch (...) {
        error = "Unknown sound input error";
    }
    std::lock_guard<std::mutex> lock(mutex);
    failure = "SDR audio input: " + error;
    ready.notify_one();
}

void CTxAudioCapture::Read(CVector<short>& frame)
{
    std::unique_lock<std::mutex> lock(mutex);
    // The SDR worker, its waiting slot and the encoder can each take a
    // frame immediately. Leave a fourth frame as a jitter reserve.
    if (!started) {
        if (!ready.wait_for(lock, std::chrono::seconds(4), [this] {
                return !failure.empty() || audio.Samples() >= 4 * frameSamples;
            }))
            throw CGenErr("Timed out waiting for live SDR audio input");
        started = true;
    }
    if (!failure.empty())
        throw CGenErr(failure);

    if (audio.Pop(frame)) {
        missing = 0;
        clock.Update(0.4 * audio.Samples() / frameSamples);
    } else {
        // Keep the modulation running through a short gap while refilling.
        frame.Reset(0);
        ++levels.audioUnderruns;
        clock = CTxClock();
        if (++missing >= 3)
            throw CGenErr("Live SDR audio input stalled");
    }
    levels.audioPpm = float(clock.RateOffset() * 1e6);
    lock.unlock();
    if (++frames % 25 == 0)
        std::cerr << "SDR audio: " << levels.audioPpm.load() << " ppm, "
                  << levels.audioUnderruns.load() << " underruns, "
                  << levels.audioOverruns.load() << " overruns" << std::endl;
}
