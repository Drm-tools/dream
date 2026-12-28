// SPDX-License-Identifier: GPL-2.0-or-later
#include "SoapyTx.h"
#include <SoapySDR/Device.hpp>
#include <SoapySDR/Errors.hpp>
#include <SoapySDR/Formats.hpp>
#include <soxr.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <iostream>
#include <locale>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <thread>

namespace {
using namespace SoapySDR;
const int tx = SOAPY_SDR_TX;

double number(const std::string& value, const char* field)
{
    std::istringstream in(value);
    in.imbue(std::locale::classic());
    double n;
    if (!(in >> n) || !in.eof() || !std::isfinite(n))
        throw std::runtime_error(std::string("Invalid ") + field + ": " + value);
    return n;
}

void checkRange(const RangeList& ranges, double value, const char* field)
{
    for (const auto& range : ranges)
        if (value >= range.minimum() && value <= range.maximum())
            return;
    if (!ranges.empty())
        throw std::runtime_error(std::string(field) + " outside device range: " + std::to_string(value));
}

void checkChoice(const std::vector<std::string>& choices, const std::string& value)
{
    if (std::find(choices.begin(), choices.end(), value) == choices.end())
        throw std::runtime_error("Unsupported TX option: " + value);
}

Kwargs options(const std::string& text)
{
    Kwargs result;
    std::istringstream in(text);
    std::string pair;
    while (std::getline(in, pair, ',')) {
        const auto pos = pair.find('=');
        if (!pos || pos == std::string::npos || pos + 1 == pair.size())
            throw std::runtime_error("Expected key=value: " + pair);
        result[pair.substr(0, pos)] = pair.substr(pos + 1);
    }
    return result;
}

struct ReleaseRadio {
    void operator()(Device* dev) const noexcept {
        try { Device::unmake(dev); } catch (...) {}
    }
};
using Radio = std::unique_ptr<Device, ReleaseRadio>;

Radio openRadio(const std::string& device)
{
    const auto args = SoapySDR::KwargsFromString(device);
    if (!args.count("driver") || args.at("driver").empty())
        throw std::runtime_error("Specify a TX device with driver=...");
    const auto matches = SoapySDR::Device::enumerate(args);
    if (matches.size() != 1)
        throw std::runtime_error(matches.empty() ? "TX device not found" :
                                 "Multiple TX devices match. Specify the serial number.");
    auto selected = args;
    selected.insert(matches.front().begin(), matches.front().end());
    Radio radio(Device::make(selected));
    if (!radio)
        throw std::runtime_error("Cannot open TX device");
    return radio;
}

size_t txChannel(Device& radio, const std::string& value)
{
    const double channel = number(value, "channel");
    if (channel < 0 || std::floor(channel) != channel || channel >= radio.getNumChannels(tx))
        throw std::runtime_error("TX channel unavailable on this device");
    return size_t(channel);
}

unsigned defaultTxRate(Device& radio)
{
    // SoapyUHD exposes the UHD device type as its driver key. At 8 MS/s
    // sc16 alone consumes the B100's 32 MB/s USB budget before framing.
    const auto key = radio.getDriverKey();
    if (key == "b100" || (key == "uhd" && radio.getHardwareKey() == "B100"))
        return 1000000;
    return 8000000;
}

SoapyTxDeviceInfo gainRange(Device& radio, size_t ch)
{
    const auto range = radio.getGainRange(tx, ch);
    SoapyTxDeviceInfo info;
    info.minimum = range.minimum();
    info.maximum = range.maximum();
    info.step = range.step();
    return info;
}

float sampleScale(float db)
{
    if (!(db >= 0 && db <= SoapyTxLevels::maxGainDb))
        throw std::runtime_error("I/Q sample gain must be between 0 and 12 dB");
    return std::pow(10.0f, db / 20.0f);
}

bool storeSample(float& out, float value) { out = value; return true; }
bool storeSample(short& out, float value)
{
    // Round only after checking the positive endpoint of signed 16-bit I/Q.
    if (value >= 32767.5f)
        return false;
    out = static_cast<short>(std::round(value));
    return true;
}
}

double SoapyTxDeviceInfo::defaultGain() const
{
    const double preferred = -6.0;
    if (preferred < minimum || preferred > maximum)
        return minimum;
    if (step > 0) {
        const double steps = (preferred - minimum) / step;
        if (std::abs(steps - std::round(steps)) > 1e-6)
            return minimum;
    }
    return preferred;
}

SoapyTxDeviceInfo SoapyTxConfig::probe() const
{
    auto radio = openRadio(device);
    const auto ch = txChannel(*radio, channel);
    auto info = gainRange(*radio, ch);
    info.defaultRate = defaultTxRate(*radio);
    for (const auto& name : radio->listGains(tx, ch)) {
        const auto stage = radio->getGainRange(tx, ch, name);
        if (stage.maximum() > stage.minimum())
            info.stages.push_back(name);
    }
    if (radio->getDriverKey() == "HackRF") {
        for (const auto& name : info.stages) {
            if (name == "AMP") info.ampDb = radio->getGainRange(tx, ch, name).maximum();
            if (name == "VGA") info.vgaMax = radio->getGainRange(tx, ch, name).maximum();
        }
    }
    return info;
}

std::vector<std::string> SoapyTxConfig::devices()
{
    std::vector<std::string> names;
    for (const auto& args : SoapySDR::Device::enumerate())
        names.push_back(SoapySDR::KwargsToString(args));
    return names;
}

// The modulator produces whole DRM frames. Keep one waiting behind the frame
// being streamed so that reading the next audio block does not interrupt RF.
struct SoapyTx::Session {
    Radio radio;
    SoapySDR::Stream* stream = nullptr;
    soxr_t converter = nullptr;
    bool active = false, pollStatus = true;
    std::shared_ptr<SoapyTxLevels> levels;
    float scale = 1, target = 1, increment = 0;
    size_t rampLength = 0, rampLeft = 0;
    size_t mtu = 0, stride = 0;
    size_t meterSamples = 0, meterWindow = 0;
    double meterEnergy = 0;
    std::atomic<unsigned>& underflows;
    std::thread worker;
    std::mutex mutex;
    std::condition_variable changed;
    std::vector<float> waiting;
    std::string error;
    std::atomic<bool> cancel{false};
    bool done = false;

    explicit Session(std::atomic<unsigned>& count) : underflows(count) {}
    ~Session()
    {
        if (worker.joinable()) {
            finish(false);
            worker.join();
        }
        shutdown();
        if (converter)
            soxr_delete(converter);
    }

    void shutdown() noexcept
    {
        if (active) {
            try { radio->deactivateStream(stream); } catch (...) {}
            active = false;
        }
        if (stream) {
            try { radio->closeStream(stream); } catch (...) {}
            stream = nullptr;
        }
        radio.reset();
    }

    void setup(const SoapyTxConfig& c, int inputRate, double offset)
    {
        const double rf = number(c.frequency, "RF frequency");
        const double lo = rf - offset;
        const double overrideRate = c.rate.empty() ? 0 : number(c.rate, "sample rate");
        levels = c.levels;
        levels->sampleRate = 0;
        levels->peakPower = 0;
        levels->meanPower = 0;
        const float sampleDb = levels->gainDb.load();
        scale = target = sampleScale(sampleDb);
        if (!(rf > 0 && lo > 0 && std::isfinite(lo)) || inputRate <= 0 ||
            (!c.rate.empty() && overrideRate < inputRate))
            throw std::runtime_error("Invalid RF frequency, IF or sample rate");

        radio = openRadio(c.device);
        const double requested = c.rate.empty() ? defaultTxRate(*radio) : overrideRate;
        if (requested < inputRate)
            throw std::runtime_error("SDR sample rate is below the modulator rate");
        const size_t ch = txChannel(*radio, c.channel);
        if (!c.clock.empty()) {
            checkChoice(radio->listClockSources(), c.clock);
            radio->setClockSource(c.clock);
        }
        for (const auto& item : options(c.settings))
            radio->writeSetting(item.first, item.second);
        if (!c.antenna.empty()) {
            checkChoice(radio->listAntennas(tx, ch), c.antenna);
            radio->setAntenna(tx, ch, c.antenna);
        }

        checkRange(radio->getSampleRateRange(tx, ch), requested, "Sample rate");
        radio->setSampleRate(tx, ch, requested);
        const double actual = radio->getSampleRate(tx, ch);
        if (!std::isfinite(actual) || actual < inputRate)
            throw std::runtime_error("Device returned an invalid TX rate");
        if (!c.bandwidth.empty()) {
            const double bw = number(c.bandwidth, "bandwidth");
            checkRange(radio->getBandwidthRange(tx, ch), bw, "Bandwidth");
            radio->setBandwidth(tx, ch, bw);
        }
        checkRange(radio->getFrequencyRange(tx, ch), lo, "LO frequency");
        radio->setFrequency(tx, ch, lo);
        const double tuned = radio->getFrequency(tx, ch);
        if (!std::isfinite(tuned) || std::abs(tuned - lo) > 1.0)
            throw std::runtime_error("Device did not accept the requested TX frequency");
        // Recheck after tuning, since the range can depend on the RF path.
        const auto range = gainRange(*radio, ch);
        const auto stages = options(c.gains);
        // Even a temporary aggregate write can enable the HackRF amplifier.
        // Leave the CLI's aggregate gain behaviour intact for partial overrides.
        const bool separate = radio->getDriverKey() == "HackRF" &&
                              stages.count("AMP") && stages.count("VGA");
        if (!separate && range.adjustable()) {
            const double gain = c.gain.empty() ? range.defaultGain() : number(c.gain, "gain");
            if (gain < range.minimum || gain > range.maximum)
                throw std::runtime_error("Gain outside device range: " + c.gain);
            radio->setGain(tx, ch, gain);
        } else if (!separate && !c.gain.empty()) {
            throw std::runtime_error("No adjustable TX gain on this channel");
        }
        for (const auto& stage : stages) {
            checkChoice(radio->listGains(tx, ch), stage.first);
            const double value = number(stage.second, "stage gain");
            checkRange({radio->getGainRange(tx, ch, stage.first)}, value, "Stage gain");
            radio->setGain(tx, ch, stage.first, value);
        }

        const auto formats = radio->getStreamFormats(tx, ch);
        const bool useShort = std::find(formats.begin(), formats.end(), SOAPY_SDR_CS16) != formats.end();
        const std::string format = useShort ? SOAPY_SDR_CS16 : SOAPY_SDR_CF32;
        checkChoice(formats, format);
        stride = 2 * (useShort ? sizeof(short) : sizeof(float));
        // Quantizing at the modulator rate spreads the rounding noise only
        // over that input band. Let libsoxr convert at the device rate.
        auto io = soxr_io_spec(SOXR_FLOAT32_I, useShort ? SOXR_INT16_I : SOXR_FLOAT32_I);
        rampLength = std::max<size_t>(1, size_t(actual * 0.01)); // 10 ms for a live gain change
        auto runtime = soxr_runtime_spec(1);
        soxr_error_t err = nullptr;
        converter = soxr_create(inputRate, actual, 2, &err, &io, nullptr, &runtime);
        if (err || !converter)
            throw std::runtime_error(soxr_strerror(err));
        SoapySDR::Kwargs streamArgs;
        if (radio->getDriverKey() == "HackRF") {
            // SoapyHackRF queues 15 transfers of 131072 complex samples by
            // default. At 1 MS/s it can accept almost two seconds before
            // applying backpressure, draining the live audio startup reserve.
            // Aim for a quarter second, retaining at least two transfers.
            const double buffers = std::max(2.0, std::floor(actual * 0.25 / 131072));
            if (buffers < 15)
                streamArgs["buffers"] = std::to_string(int(buffers));
        }
        stream = radio->setupStream(tx, format, {ch}, streamArgs);
        if (!stream)
            throw std::runtime_error("Cannot configure TX stream");
        mtu = std::min<size_t>(radio->getStreamMTU(stream), 16384);
        if (!mtu)
            throw std::runtime_error("Invalid TX stream MTU");
        meterWindow = size_t(actual / 10); // about 100 ms of complex samples
        levels->sampleRate = actual;
        levels->spectrum.begin(actual, tuned, rf);
        std::cerr << "SoapySDR TX: " << radio->getDriverKey() << " channel " << ch
                  << ", LO " << std::to_string(lo) << " Hz, " << actual << " S/s, " << format
                  << ", I/Q sample gain " << sampleDb << " dB" << std::endl;
        // Gain readback is optional. Report individual stages so e.g. a
        // HackRF AMP change is distinguishable from a VGA adjustment.
        try {
            for (const auto& name : radio->listGains(tx, ch)) {
                const double value = radio->getGain(tx, ch, name);
                std::cerr << "SoapySDR TX gain: " << name << "=" << value << " dB" << std::endl;
            }
        } catch (const std::exception&) {}
        worker = std::thread(&Session::run, this);
    }

    void underrun()
    {
        const unsigned n = ++underflows;
        if (n == 1 || n % 100 == 0)
            std::cerr << "SoapySDR TX underruns: " << n << std::endl;
    }

    // Apply gain after interpolation so the meter includes inter-sample peaks.
    // Preserve the original samples exactly at unity. Never send an overloaded block.
    template<typename T>
    void adjustLevel(T* iq, size_t count, float fullScale)
    {
        const float requested = sampleScale(levels->gainDb.load());
        if (requested != target) {
            target = requested;
            rampLeft = rampLength;
            increment = (target - scale) / rampLength;
        }
        float peak = 0;
        double energy = 0;
        for (size_t n = 0; n < count; ++n) {
            if (rampLeft) {
                --rampLeft;
                scale = target - rampLeft * increment;
            }
            const float i = iq[2 * n] * scale, q = iq[2 * n + 1] * scale;
            const float power = i * i + q * q;
            peak = std::max(peak, power);
            energy += power;
            if (scale != 1) {
                if (power >= fullScale * fullScale ||
                    !storeSample(iq[2 * n], i) || !storeSample(iq[2 * n + 1], q)) {
                    levels->spectrum.fullScale = true;
                    throw std::runtime_error("I/Q peak reached full scale. Reduce I/Q sample gain.");
                }
            }
        }
        meterEnergy += energy / (fullScale * fullScale);
        meterSamples += count;
        if (meterSamples >= meterWindow && meterSamples) {
            levels->meanPower = float(meterEnergy / meterSamples);
            meterEnergy = 0;
            meterSamples = 0;
        }
        peak /= fullScale * fullScale;
        if (peak >= 1)
            levels->spectrum.fullScale = true;
        float old = levels->peakPower.load();
        while (peak > old && !levels->peakPower.compare_exchange_weak(old, peak)) {}
    }

    void send(const void* data, size_t count)
    {
        if (cancel || !count)
            return;
        if (!active) {
            const int rc = radio->activateStream(stream);
            if (rc != 0)
                throw std::runtime_error(std::string("TX activation failed: ") + SoapySDR::errToStr(rc));
            active = true;
        }
        unsigned stalls = 0;
        for (size_t pos = 0; pos < count && !cancel; ) {
            const void* buffers[] = {static_cast<const char*>(data) + pos * stride};
            int flags = 0;
            const size_t batch = std::min(mtu, count - pos);
            const int n = radio->writeStream(stream, buffers, batch, flags, 0, 100000);
            if (n > 0 && size_t(n) <= batch) {
                pos += n;
                stalls = 0;
            } else if (n == SOAPY_SDR_TIMEOUT || n == 0 || n == SOAPY_SDR_UNDERFLOW) {
                if (n == SOAPY_SDR_UNDERFLOW)
                    underrun();
                if (++stalls >= 10)
                    throw std::runtime_error("TX stream stalled");
            } else {
                throw std::runtime_error(std::string("TX write failed: ") + SoapySDR::errToStr(n));
            }
        }
        if (pollStatus && active && !cancel) {
            size_t mask = 0;
            int flags = 0;
            long long time = 0;
            const int result = radio->readStreamStatus(stream, mask, flags, time, 0);
            if (result == SOAPY_SDR_NOT_SUPPORTED)
                pollStatus = false;
            else if (result == SOAPY_SDR_UNDERFLOW)
                underrun();
            else if (result < 0 && result != SOAPY_SDR_TIMEOUT)
                throw std::runtime_error(SoapySDR::errToStr(result));
        }
    }

    void finish(bool drain)
    {
        std::lock_guard<std::mutex> lock(mutex);
        done = true;
        cancel = !drain;
        changed.notify_all();
    }

    void run()
    {
        try {
            std::vector<float> frame;
            std::vector<short> shorts;
            std::vector<float> floats;
            if (stride == 2 * sizeof(short))
                shorts.resize(2 * 16384);
            else
                floats.resize(2 * 16384);
            void* output = shorts.empty() ? static_cast<void*>(floats.data()) : shorts.data();
            while (!cancel) {
                std::unique_lock<std::mutex> lock(mutex);
                const auto ready = [this] { return done || !waiting.empty(); };
                if (!active)
                    changed.wait(lock, ready);
                else if (!changed.wait_for(lock, std::chrono::seconds(1), ready))
                    throw std::runtime_error("No new TX samples for one second");
                if (cancel)
                    break;
                frame.clear();
                frame.swap(waiting);
                changed.notify_all();
                lock.unlock();

                // Empty input signals EOF only on a graceful close.
                size_t pos = 0;
                do {
                    size_t consumed = 0, produced = 0;
                    const auto err = soxr_process(converter, frame.empty() ? nullptr : frame.data() + pos * 2,
                        frame.size() / 2 - pos, &consumed, output, 16384, &produced);
                    if (err)
                        throw std::runtime_error(err);
                    if (frame.empty() && !produced)
                        break;
                    if (!consumed && !produced)
                        throw std::runtime_error("TX resampler stalled");
                    pos += consumed;
                    if (shorts.empty())
                        adjustLevel(floats.data(), produced, 1.0f);
                    else
                        adjustLevel(shorts.data(), produced, 32768.0f);
                    send(output, produced);
                    // Copy only accepted samples, once per block even on short writes.
                    if (produced && !cancel) {
                        if (shorts.empty())
                            levels->spectrum.capture(floats.data(), produced, 1.0f);
                        else
                            levels->spectrum.capture(shorts.data(), produced, 1.0f / 32768);
                    }
                } while (!cancel && (frame.empty() || pos < frame.size() / 2));
                if (frame.empty())
                    break;
            }
        } catch (const std::exception& e) {
            std::lock_guard<std::mutex> lock(mutex);
            error = std::string("Stream stopped: ") + e.what();
            changed.notify_all();
        }
        shutdown();
    }
};

SoapyTx::SoapyTx() = default;
SoapyTx::~SoapyTx() = default;

void SoapyTx::open(const SoapyTxConfig& config, int inputRate, double offset)
{
    close();
    underflows = 0;
    std::unique_ptr<Session> next(new Session(underflows));
    next->setup(config, inputRate, offset);
    session = std::move(next);
}

void SoapyTx::write(const float* iq, size_t count)
{
    if (!session || !iq || !count)
        throw std::runtime_error("No TX session or samples");
    auto& s = *session;
    std::unique_lock<std::mutex> lock(s.mutex);
    s.changed.wait(lock, [&s] { return s.waiting.empty() || !s.error.empty(); });
    if (!s.error.empty())
        throw std::runtime_error(s.error);
    s.waiting.assign(iq, iq + 2 * count);
    s.changed.notify_all();
}

void SoapyTx::close(bool drain)
{
    if (!session)
        return;
    auto s = std::move(session);
    s->finish(drain);
    s->worker.join();
    if (drain && !s->error.empty())
        throw std::runtime_error(s->error);
}
