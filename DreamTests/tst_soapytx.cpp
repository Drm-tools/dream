// SPDX-License-Identifier: GPL-2.0-or-later
// No hardware required. Register only a synthetic TX device for this driver key.
#include "../src/sound/SoapyTx.h"
#include <SoapySDR/Device.hpp>
#include <SoapySDR/Formats.hpp>
#include <SoapySDR/Registry.hpp>
#include <SoapySDR/Errors.h>
#include <algorithm>
#include <cassert>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
using namespace SoapySDR;
struct Results {
    int devices = 0, streams = 0, active = 0, calls = 0, gainWrites = 0;
    double lo = 0, gain = 0, stage = 0, rate = 0;
    bool clock = false, antenna = false, setting = false, bandwidth = false;
    std::vector<float> samples;
    Kwargs streamArgs;
    std::map<std::string, double> named;
} result;

class MockTx : public Device {
    std::string mode;
    bool reported = false;
public:
    explicit MockTx(const std::string& m) : mode(m) { ++result.devices; }
    ~MockTx() override { --result.devices; }
    std::string getDriverKey() const override {
        if (mode == "b100") return "b100"; // SoapyUHD 0.4.1
        if (mode == "uhd-b100" || mode == "uhd-b210") return "uhd";
        return mode == "hackrf" ? "HackRF" : "dreamtest";
    }
    std::string getHardwareKey() const override { return mode == "uhd-b100" ? "B100" : "B210"; }
    size_t getNumChannels(int d) const override { return d == SOAPY_SDR_TX ? 2 : 0; }
    std::vector<std::string> getStreamFormats(int, size_t) const override
    { return {mode == "float" ? SOAPY_SDR_CF32 : SOAPY_SDR_CS16}; }
    std::vector<std::string> listClockSources() const override { return {"external"}; }
    void setClockSource(const std::string& value) override { result.clock = value == "external"; }
    std::vector<std::string> listAntennas(int, size_t) const override { return {"TX1"}; }
    void setAntenna(int, size_t, const std::string& value) override { result.antenna = value == "TX1"; }
    void writeSetting(const std::string& k, const std::string& v) override
    { result.setting = k == "test" && v == "true"; }
    RangeList getBandwidthRange(int, size_t) const override { return {{20000, 500000}}; }
    void setBandwidth(int, size_t, double value) override { result.bandwidth = value == 300000; }
    RangeList getSampleRateRange(int, size_t) const override { return {{48000, 8000000}}; }
    void setSampleRate(int, size_t, double value) override { result.rate = value; }
    double getSampleRate(int, size_t) const override { return result.rate; }
    RangeList getFrequencyRange(int, size_t) const override { return {{1000000, 50000000}}; }
    void setFrequency(int, size_t, double value, const Kwargs&) override { result.lo = value; }
    double getFrequency(int, size_t) const override { return result.lo; }
    Range getGainRange(int, size_t ch) const override {
        if (mode == "fixed" || ch == 0) return {};
        if (mode == "b100") return {-20, 0, 0.1};
        if (mode == "hackrf") return {0, 61};
        if (mode == "positive") return {2, 30};
        if (mode == "stepped") return {-15, 15, 5};
        return {-10, 30};
    }
    Range getGainRange(int, size_t, const std::string& name) const override {
        if (mode == "hackrf") return name == "VGA" ? Range(0, 47, 1) : Range(0, 14, 14);
        if (mode == "fixed") return {5, 5};
        if (mode == "b100") return {-20, 0, 0.1};
        return {0, 10};
    }
    std::vector<std::string> listGains(int, size_t ch) const override {
        if (ch == 0) return {};
        if (mode == "b100") return {"DAC-pga"};
        if (mode == "hackrf") return {"VGA","AMP"};
        return {"IF"};
    }
    void setGain(int, size_t, double value) override { ++result.gainWrites; result.gain = value; }
    void setGain(int, size_t, const std::string& name, double value) override {
        result.stage = value;
        result.named[name] = value;
    }
    Stream* setupStream(int d, const std::string&, const std::vector<size_t>& ch, const Kwargs& args) override
    {
        assert(d == SOAPY_SDR_TX && ch.size() == 1 && ch[0] == 1);
        result.streamArgs = args;
        if (mode != "hackrf") assert(args.empty());
        ++result.streams;
        return reinterpret_cast<Stream*>(this);
    }
    void closeStream(Stream*) override { --result.streams; }
    size_t getStreamMTU(Stream*) const override { return 511; }
    int activateStream(Stream*, int, long long, size_t) override { ++result.active; return 0; }
    int deactivateStream(Stream*, int, long long) override { --result.active; return 0; }
    int readStreamStatus(Stream*, size_t&, int&, long long&, long) override
    {
        if (reported) return SOAPY_SDR_TIMEOUT;
        reported = true;
        return SOAPY_SDR_UNDERFLOW;
    }
    int writeStream(Stream*, const void* const* buffers, size_t n, int&, long long, long) override
    {
        assert(result.active && n <= 511);
        if (mode == "stalled" || !result.calls++) return SOAPY_SDR_TIMEOUT;
        n = std::min<size_t>(n, 241); // short writes
        for (size_t i = 0; i < 2 * n; ++i)
            result.samples.push_back(mode == "float" ? static_cast<const float*>(buffers[0])[i]
                                    : static_cast<const short*>(buffers[0])[i] / 32768.f);
        return int(n);
    }
};

KwargsList findMock(const Kwargs& args)
{
    if (!args.count("driver") || args.at("driver") != "dreamtest") return {};
    return {args};
}
Device* makeMock(const Kwargs& args) { return new MockTx(args.at("serial")); }
Registry registration("dreamtest", findMock, makeMock, SOAPY_SDR_ABI_VERSION);
}

int main()
{
    SoapyTx output;
    SoapyTxConfig cfg;
    cfg.frequency = "14300000";
    cfg.channel = "1";
    // A blank rate follows the selected radio, even after switching devices.
    // The setup dialog and the command-line path must agree.
    const struct { const char* serial; unsigned rate; } defaults[] = {
        {"b100", 1000000}, {"uhd-b210", 8000000}, {"uhd-b100", 1000000},
        {"hackrf", 8000000}, {"short", 8000000}
    };
    for (const auto& test : defaults) {
        result = Results();
        cfg.device = std::string("driver=dreamtest,serial=") + test.serial;
        assert(cfg.probe().defaultRate == test.rate);
        assert(!result.rate && !result.streams);
        output.open(cfg, 48000, 6000);
        assert(result.rate == test.rate && cfg.levels->sampleRate == test.rate);
        output.close();
    }
    cfg.device = "driver=dreamtest,serial=b100";
    for (const auto& rate : {"2000000", "8000000"}) {
        cfg.rate = rate;
        output.open(cfg, 48000, 6000);
        assert(result.rate == std::stod(rate));
        output.close();
    }
    for (const auto& rate : {"0", "-1", "20000", "1MHz"}) {
        cfg.rate = rate;
        try { output.open(cfg, 48000, 6000); assert(false); }
        catch (const std::runtime_error&) {}
        assert(!result.devices && !result.streams);
    }
    result = Results();
    cfg.rate = "1000000";
    cfg.gains = "IF=4";
    cfg.antenna = "TX1";
    cfg.clock = "external";
    cfg.bandwidth = "300000";
    cfg.settings = "test=true";
    std::vector<float> iq(2 * 19200);
    for (size_t i = 0; i < iq.size()/2; ++i) {
        const double phase = i * 6.283185307179586 * 6000 / 48000;
        iq[2*i] = float(12000 * cos(phase) / 32768);
        iq[2*i+1] = float(12000 * sin(phase) / 32768);
    }
    for (const auto& rate : {"1000000", "2000000", "4000000", "8000000"}) {
        result = Results();
        auto hack = cfg;
        hack.device = "driver=dreamtest,serial=hackrf";
        hack.rate = rate;
        const auto limits = hack.probe();
        assert(limits.separateAmp() && limits.ampDb == 14 && limits.vgaMax == 47);
        hack.gain = "30";
        hack.gains = hack.rate == "8000000" ? "AMP=14,VGA=0" : "AMP=0,VGA=30";
        output.open(hack, 48000, 6000);
        output.close(false);
        assert(result.gainWrites == 0);
        assert(result.named.at("AMP") == (hack.rate == "8000000" ? 14 : 0));
        assert(result.named.at("VGA") == (hack.rate == "8000000" ? 0 : 30));
        if (hack.rate == "8000000") assert(result.streamArgs.empty());
        else assert(result.streamArgs.at("buffers") ==
                    (hack.rate == "4000000" ? "7" : hack.rate == "2000000" ? "3" : "2"));
    }
    // The DRM30 sound card's amplified I/Q reference is 4x. A 12 dB
    // digital boost must approximate it regardless of device rate or RF gain.
    for (const auto& serial : {"hackrf", "b100"}) {
        result = Results();
        auto test = cfg;
        test.device = std::string("driver=dreamtest,serial=") + serial;
        const bool hack = std::string(serial) == "hackrf";
        test.gains = hack ? "AMP=0,VGA=20" : "";
        test.rate = hack ? "1000000" : "250000";
        test.levels->gainDb = 12;
        auto base = iq;
        for (auto& sample : base) sample *= 0.25f;
        output.open(test, 48000, 6000);
        assert(test.levels->meanPower == 0);
        output.write(base.data(), base.size()/2);
        output.close(true);
        assert(result.samples.size() == (hack ? 800000u : 200000u));
        double power = 0;
        for (auto sample : result.samples) power += sample * sample;
        const double rms = std::sqrt(2 * power / result.samples.size());
        assert(std::abs(20 * std::log10(rms / (12000.0/32768))) < 0.05);
        assert(std::abs(std::sqrt(test.levels->meanPower.load()) - rms) < 0.001);
        if (hack) assert(!result.gainWrites && result.named.at("AMP") == 0 && result.named.at("VGA") == 20);
        else assert(result.gain == -6);
        test.levels->gainDb = 0;
    }
    for (const auto& serial : {"short", "float"}) {
        result = Results();
        cfg.device = std::string("driver=dreamtest,serial=") + serial;
        auto& tap = cfg.levels->spectrum;
        tap.request();
        output.open(cfg, 48000, 6000);
        assert(!tap.fullScale && !tap.ready());
        assert(result.lo == 14294000 && result.gain == -6 && result.stage == 4);
        assert(!result.active);
        assert(result.clock && result.antenna && result.bandwidth && result.setting);
        for (int i = 0; i < 2; ++i)
            output.write(iq.data(), iq.size()/2);
        output.close(true);
        assert(!result.active && !result.streams && !result.devices);
        assert(output.underruns() == 1);
        assert(result.samples.size() == 2 * 800000);
        const auto* snapshot = tap.ready();
        assert(snapshot && snapshot->rate == 1000000 && snapshot->lo == result.lo);
        assert(snapshot->reference == 14300000 && snapshot->count == 32768);
        // Includes a timeout and many short writes. No repeated or skipped samples.
        assert(std::equal(result.samples.begin(), result.samples.begin() + 2 * snapshot->count,
                          snapshot->iq.get()));
        // Positive I/Q, correct rate and phase through the frame boundary.
        for (int i = 398000; i < 402000; ++i) {
            const double phase = i * 6.283185307179586 * 6000 / 1000000;
            assert(std::abs(result.samples[2*i] - 12000*cos(phase)/32768) < .001);
            assert(std::abs(result.samples[2*i+1] - 12000*sin(phase)/32768) < .001);
        }

        // A carrier exactly on the 16-bit grid plus a tone smaller than
        // half a step. Rounding before interpolation erases the tone.
        // Measure it coherently after conversion to each device format.
        for (const int rate : {48000, 192000}) {
            result = Results();
            const double tau = 2 * std::acos(-1.);
            const double tone = rate / 16;
            const double level = 0.375 / 32768;
            std::vector<float> signal(2 * (rate / 10));
            for (size_t n = 0; n < signal.size()/2; ++n) {
                const double phase = tau * n / 16;
                signal[2*n]   = float(0.25 * std::cos(4*phase) + level * std::cos(phase));
                signal[2*n+1] = float(0.25 * std::sin(4*phase) + level * std::sin(phase));
            }
            output.open(cfg, rate, 0);
            output.write(signal.data(), signal.size()/2);
            output.close(true);
            assert(result.samples.size() == 200000);
            double sum = 0;
            for (int n = 20000; n < 80000; ++n) {
                const double phase = tau * tone * n / result.rate;
                sum += result.samples[2*n] * std::cos(phase) + result.samples[2*n+1] * std::sin(phase);
            }
            assert(std::abs(sum / 60000 - level) < 0.05 / 32768);
        }

        // Boost both components equally without touching hardware gain.
        result = Results();
        tap.request();
        output.open(cfg, 48000, 6000);
        assert(cfg.levels->peakPower == 0);
        cfg.levels->gainDb = 6; // live change, ramp over 10 ms
        output.write(iq.data(), iq.size()/2);
        output.close(true);
        assert(result.gain == -6 && result.stage == 4 && result.samples.size() == 800000);
        const double amplitude = 12000 * std::pow(10.0, 6.0/20) / 32768;
        const auto& samples = result.samples;
        assert(tap.ready() && std::equal(samples.begin(), samples.begin() + 2 * tap.ready()->count,
                                         tap.ready()->iq.get()));
        const double halfway = std::hypot(samples[10000], samples[10001]);
        assert(std::abs(halfway - (12000.0/32768 + amplitude)/2) < .002);
        double peak = 0;
        for (size_t i = 0; i < samples.size(); i += 2)
            peak = std::max(peak, double(samples[i]*samples[i] + samples[i+1]*samples[i+1]));
        assert(std::abs(cfg.levels->peakPower.exchange(0) - peak) < .0001);
        for (int i = 190000; i < 210000; ++i) {
            const double phase = i * 6.283185307179586 * 6000 / 1000000;
            assert(std::abs(result.samples[2*i] - amplitude*cos(phase)) < .001);
            assert(std::abs(result.samples[2*i+1] - amplitude*sin(phase)) < .001);
        }

        // Reject the whole overflowing buffer before it reaches the radio.
        result = Results();
        cfg.levels->gainDb = 12;
        tap.request();
        output.open(cfg, 48000, 6000);
        output.write(iq.data(), iq.size()/2);
        try { output.close(true); assert(false); }
        catch (const std::runtime_error& e) {
            assert(std::string(e.what()).find("full scale") != std::string::npos);
        }
        assert(result.samples.empty() && !result.active && !result.streams && !result.devices);
        assert(tap.fullScale && !tap.ready());
        cfg.levels->gainDb = 0;
    }

    for (float invalid : {-1.f, 12.1f, std::nanf("")}) {
        cfg.levels->gainDb = invalid;
        try { output.open(cfg, 48000, 6000); assert(false); } catch (const std::runtime_error&) {}
        assert(!result.devices && !result.streams);
    }
    cfg.levels->gainDb = 0;

    cfg.device = "driver=dreamtest,serial=stalled";
    for (const auto& freq : {"14300000", "100", "123MHz", ""}) {
        cfg.frequency = freq;
        bool failed = false;
        try {
            output.open(cfg, 48000, 6000);
            output.write(iq.data(), iq.size()/2);
            output.close(true);
        } catch (const std::runtime_error&) { failed = true; }
        assert(failed && !result.active && !result.streams && !result.devices);
    }
    cfg.device = "driver=dreamtest,serial=short";
    cfg.frequency = "14300000";
    cfg.gain = "11";
    output.open(cfg, 48000, 4500);
    assert(result.lo == 14295500 && result.gain == 11);
    output.close(); // stop before any samples have been sent
    assert(!result.active && !result.streams && !result.devices);

    result = Results();
    cfg.device = "driver=dreamtest,serial=b100";
    cfg.gain.clear();
    cfg.gains.clear();
    const auto b100 = cfg.probe();
    assert(b100.adjustable() && b100.minimum == -20 && b100.maximum == 0);
    assert(b100.step == 0.1 && b100.defaultGain() == -6 && b100.stages.at(0) == "DAC-pga");
    cfg.channel = "0";
    assert(!cfg.probe().adjustable());
    cfg.channel = "2";
    try { cfg.probe(); assert(false); } catch (const std::runtime_error&) {}
    assert(!result.devices && !result.streams && !result.gainWrites);
    cfg.channel = "1";
    for (const auto& serial : {"b100", "positive", "stepped", "fixed"}) {
        result = Results();
        cfg.device = std::string("driver=dreamtest,serial=") + serial;
        const auto info = cfg.probe();
        output.open(cfg, 48000, 6000);
        if (std::string(serial) == "fixed") {
            assert(!info.adjustable() && info.stages.empty() && result.gainWrites == 0);
        } else {
            assert(result.gainWrites == 1 && result.gain == info.defaultGain());
            assert(result.gain == (std::string(serial) == "b100" ? -6 : info.minimum));
        }
        output.close();
        cfg.gain = "31";
        try { output.open(cfg, 48000, 6000); assert(false); } catch (const std::runtime_error&) {}
        assert(!result.devices && !result.streams && !result.active);
        cfg.gain.clear();
    }
    std::cout << "SoapySDR TX tests passed" << std::endl;
    return 0;
}
