// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "TxSpectrumTap.h"
#include <atomic>
#include <memory>
#include <string>
#include <vector>

struct SoapyTxDeviceInfo {
    unsigned defaultRate = 0;
    double minimum = 0, maximum = 0, step = 0;
    std::vector<std::string> stages;
    // HackRF aggregate gain may switch on the RF amplifier implicitly.
    double vgaMax = 0, ampDb = 0;
    bool separateAmp() const { return vgaMax > 0 && ampDb > 0; }
    bool adjustable() const { return maximum > minimum; }
    double defaultGain() const;
};

// Only these values are shared between the display and the active stream.
struct SoapyTxLevels {
    static constexpr int maxGainDb = 12;
    std::atomic<float> gainDb{0};
    std::atomic<float> peakPower{0}, meanPower{0};
    std::atomic<double> sampleRate{0};
    std::atomic<bool> audioClock{false};
    std::atomic<float> audioPpm{0};
    std::atomic<unsigned> audioUnderruns{0}, audioOverruns{0};
    TxSpectrumTap spectrum;
};

// Explicit TX selection, independent of the receiver's sound output.
struct SoapyTxConfig {
    std::string device, frequency, rate, channel = "0"; // empty rate follows the selected radio
    std::string gain, gains, bandwidth, antenna, clock, settings;
    std::shared_ptr<SoapyTxLevels> levels = std::make_shared<SoapyTxLevels>();
    static std::vector<std::string> devices();
    SoapyTxDeviceInfo probe() const;
};

class SoapyTx {
public:
    SoapyTx();
    ~SoapyTx();
    void open(const SoapyTxConfig&, int inputRate, double carrierOffset);
    // Normalized, interleaved I/Q. Count is in complex samples.
    void write(const float* iq, size_t count);
    void close(bool drain = false);
    unsigned underruns() const { return underflows.load(); }

private:
    struct Session;
    std::atomic<unsigned> underflows{0};
    std::unique_ptr<Session> session;
};
