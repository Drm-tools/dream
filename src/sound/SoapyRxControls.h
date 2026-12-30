#ifndef SOAPY_RX_CONTROLS_H
#define SOAPY_RX_CONTROLS_H

#include <SoapySDR/Device.hpp>
#include <algorithm>
#include <cmath>
#include <exception>
#include <map>
#include <mutex>
#include <string>
#include <vector>

// The GUI only sees snapshots. Only the receiver thread calls the driver.
// A generation identifies one open stream, even if the device is reopened.
class SoapyRxControls
{
public:
    struct Gain {
        std::string name;
        double minimum, maximum, step, value;
    };
    struct Rates {
        std::vector<int> presets;
        SoapySDR::RangeList ranges;

        bool accepts(int hz, int output) const
        {
            if (hz <= 0 || hz < output) return false;
            if (std::find(presets.begin(), presets.end(), hz) != presets.end()) return true;
            for (const auto& range : ranges) {
                if (hz >= range.minimum() && hz <= range.maximum() &&
                    (range.step() <= 0 || std::abs(std::remainder(hz - range.minimum(), range.step())) < 0.001))
                    return true;
            }
            return false;
        }
    };
    struct State {
        unsigned generation = 0;
        bool active = false, hasAgc = false, agc = false;
        bool hasCorrection = false;
        double correction = 0;
        int initialKhz = 0;
        int sampleRate = 0, outputRate = 0;
        Rates rates;
        std::vector<Gain> gains;
        std::string error;
    };

    State snapshot() const
    {
        std::lock_guard<std::mutex> lock(mutex);
        return state;
    }

    void close()
    {
        std::lock_guard<std::mutex> lock(mutex);
        const unsigned next = state.generation + 1;
        state = State();
        state.generation = next;
        pending = Changes();
        requestedRate = 0;
    }

    // Discrete rates are authoritative. For continuous ranges offer
    // common rates and the first usable step at or above the DSP rate.
    static Rates sampleRates(SoapySDR::Device& device, int output)
    {
        SoapySDR::RangeList ranges;
        try { ranges = device.getSampleRateRange(SOAPY_SDR_RX, 0); }
        catch (const std::exception&) {}
        if (ranges.empty()) {
            try {
                for (double rate : device.listSampleRates(SOAPY_SDR_RX, 0))
                    ranges.emplace_back(rate, rate);
            } catch (const std::exception&) {}
        }
        Rates result;
        auto& rates = result.presets;
        for (const auto& range : ranges) {
            const double lo = range.minimum(), hi = range.maximum(), step = range.step();
            if (!(hi >= output && hi >= lo && lo >= 0)) continue;
            if (hi > std::max<double>(output, lo))
                result.ranges.push_back(range);
            const auto add = [&](double value) {
                if (value >= output && value >= lo && value <= hi && value <= 2147483647)
                    rates.push_back(int(std::round(value)));
            };
            const double start = std::max<double>(output, lo);
            add(step > 0 ? lo + std::ceil((start - lo) / step) * step : start);
            for (double rate : {48000, 96000, 192000, 250000, 384000, 500000, 768000,
                                1000000, 1536000, 2000000, 2048000, 2400000, 3000000,
                                4000000, 6000000, 8000000, 10000000, 16000000, 20000000}) {
                if (step <= 0 || std::abs(std::remainder(rate - lo, step)) < 0.001) add(rate);
            }
        }
        std::sort(rates.begin(), rates.end());
        rates.erase(std::unique(rates.begin(), rates.end()), rates.end());
        return result;
    }

    void open(SoapySDR::Device& device, int actual = 0, int output = 0,
              const Rates& rates = {}, const std::string& error = {})
    {
        close();
        State s = snapshot();
        s.active = true;
        s.sampleRate = actual;
        s.outputRate = output;
        s.rates = rates;
        s.error = error;
        try { s.initialKhz = int(device.getFrequency(SOAPY_SDR_RX, 0) / 1000.0 + 0.5); }
        catch (const std::exception&) {}
        try {
            s.hasAgc = device.hasGainMode(SOAPY_SDR_RX, 0);
            if (s.hasAgc) s.agc = device.getGainMode(SOAPY_SDR_RX, 0);
        } catch (const std::exception&) { s.hasAgc = false; }

        try {
            s.hasCorrection = device.hasFrequencyCorrection(SOAPY_SDR_RX, 0);
            if (s.hasCorrection) s.correction = device.getFrequencyCorrection(SOAPY_SDR_RX, 0);
        } catch (const std::exception&) { s.hasCorrection = false; }

        std::vector<std::string> names;
        try { names = device.listGains(SOAPY_SDR_RX, 0); }
        catch (const std::exception&) {}
        // Some drivers expose only an overall gain.
        if (names.empty()) names.emplace_back();
        for (const auto& name : names) {
            try {
                const auto range = name.empty() ? device.getGainRange(SOAPY_SDR_RX, 0)
                    : device.getGainRange(SOAPY_SDR_RX, 0, name);
                if (range.maximum() > range.minimum())
                    s.gains.push_back({name, range.minimum(), range.maximum(),
                                       range.step(), readGain(device, name)});
            } catch (const std::exception&) {} // Optional stage unavailable
        }
        publish(s);
    }

    bool setRate(unsigned generation, int rate)
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (!valid(generation) || !state.rates.accepts(rate, state.outputRate)) return false;
        requestedRate = rate;
        return true;
    }

    int takeRate()
    {
        std::lock_guard<std::mutex> lock(mutex);
        const int rate = requestedRate;
        requestedRate = 0;
        return rate;
    }

    void tune(unsigned generation, int khz)
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (valid(generation) && khz > 0) pending.khz = khz;
    }

    void setCorrection(unsigned generation, double ppm)
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (!valid(generation) || !state.hasCorrection || !std::isfinite(ppm)) return;
        pending.correct = true;
        pending.ppm = ppm;
    }

    void setAgc(unsigned generation, bool enabled)
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (valid(generation) && state.hasAgc) {
            pending.agc = enabled;
            if (enabled) pending.gains.clear();
        }
    }

    void setGain(unsigned generation, const std::string& name, double value)
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (!valid(generation) || state.agc || pending.agc == 1) return;
        for (const auto& gain : state.gains)
            if (gain.name == name && value >= gain.minimum && value <= gain.maximum)
                pending.gains[name] = value;
    }

    template<class Tune>
    void apply(SoapySDR::Device& device, Tune tuneReceiver)
    {
        Changes changes;
        State s;
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (!pending.khz && !pending.correct && pending.agc < 0 && pending.gains.empty()) return;
            std::swap(changes, pending);
            s = state;
        }
        s.error.clear();
        try {
            if (changes.correct)
                device.setFrequencyCorrection(SOAPY_SDR_RX, 0, changes.ppm);
            if (changes.khz) {
                tuneReceiver(changes.khz);
                s.initialKhz = changes.khz;
            }
            if (changes.agc >= 0)
                device.setGainMode(SOAPY_SDR_RX, 0, changes.agc != 0);
            for (const auto& item : changes.gains) {
                if (item.first.empty()) device.setGain(SOAPY_SDR_RX, 0, item.second);
                else device.setGain(SOAPY_SDR_RX, 0, item.first, item.second);
            }
        } catch (const std::exception& e) { s.error = e.what(); }
        // Drivers can round a request or adjust neighbouring stages.
        try {
            if (changes.correct) s.correction = device.getFrequencyCorrection(SOAPY_SDR_RX, 0);
            if (s.hasAgc) s.agc = device.getGainMode(SOAPY_SDR_RX, 0);
            if (changes.agc >= 0 && s.agc != bool(changes.agc) && s.error.empty())
                s.error = "The receiver did not accept the AGC setting.";
            for (auto& g : s.gains) g.value = readGain(device, g.name);
        } catch (const std::exception& e) { s.error = e.what(); }
        publish(s);
    }

private:
    struct Changes {
        int khz = 0, agc = -1;
        bool correct = false;
        double ppm = 0;
        std::map<std::string, double> gains;
    };
    mutable std::mutex mutex;
    State state;
    Changes pending;
    int requestedRate = 0;

    bool valid(unsigned generation) const
    {
        return state.active && state.generation == generation;
    }

    void publish(const State& s)
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (state.generation == s.generation) state = s;
    }

    static double readGain(SoapySDR::Device& device, const std::string& name)
    {
        return name.empty() ? device.getGain(SOAPY_SDR_RX, 0)
                            : device.getGain(SOAPY_SDR_RX, 0, name);
    }
};
#endif
