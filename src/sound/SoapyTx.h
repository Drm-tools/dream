// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <atomic>
#include <memory>
#include <string>
#include <vector>

struct SoapyTxGain {
    double minimum = 0, maximum = 0, step = 0;
    std::vector<std::string> stages;
    bool adjustable() const { return maximum > minimum; }
    double defaultValue() const;
};

// Explicit TX selection, independent of the receiver's sound output.
struct SoapyTxConfig {
    std::string device, frequency, rate = "8000000", channel = "0";
    std::string gain, gains, bandwidth, antenna, clock, settings;
    static std::vector<std::string> devices();
    SoapyTxGain probeGain() const;
};

class SoapyTx {
public:
    SoapyTx();
    ~SoapyTx();
    void open(const SoapyTxConfig&, int inputRate, double carrierOffset);
    void write(const short* iq, size_t count); // complex samples
    void close(bool drain = false);
    unsigned underruns() const { return underflows.load(); }

private:
    struct Session;
    std::atomic<unsigned> underflows{0};
    std::unique_ptr<Session> session;
};
