// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "../resample/TxClock.h"
#include "soundinterface.h"
#include "SoapyTx.h"
#include <condition_variable>
#include <mutex>
#include <thread>

// Only the capture worker waits for the sound card. After priming, the
// transmitter takes one 400 ms block whenever the SDR makes room for it.
class CTxAudioCapture
{
public:
    CTxAudioCapture(CSoundInInterface& input, CParameter& parameters,
                    int sampleRate, int frameSamples, SoapyTxLevels& levels);
    ~CTxAudioCapture();
    void Read(CVector<short>& frame);

private:
    void Capture(CParameter& parameters);

    CSoundInInterface& input;
    SoapyTxLevels& levels;
    const size_t frameSamples;
    CVector<short> chunk;
    CTxStereoResampler audio;
    CTxClock clock;
    std::mutex mutex;
    std::condition_variable ready;
    std::string failure;
    std::thread worker;
    bool started = false;
    unsigned frames = 0, missing = 0;
};
