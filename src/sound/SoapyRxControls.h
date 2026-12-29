#ifndef SOAPY_RX_CONTROLS_H
#define SOAPY_RX_CONTROLS_H

#include <SoapySDR/Device.hpp>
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
    struct State {
        unsigned generation = 0;
        bool active = false, hasAgc = false, agc = false;
        int initialKhz = 0;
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
    }

    void open(SoapySDR::Device& device)
    {
        close();
        State s = snapshot();
        s.active = true;
        try { s.initialKhz = int(device.getFrequency(SOAPY_SDR_RX, 0) / 1000.0 + 0.5); }
        catch (const std::exception&) {}
        try {
            s.hasAgc = device.hasGainMode(SOAPY_SDR_RX, 0);
            if (s.hasAgc) s.agc = device.getGainMode(SOAPY_SDR_RX, 0);
        } catch (const std::exception&) { s.hasAgc = false; }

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

    void tune(unsigned generation, int khz)
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (valid(generation) && khz > 0) pending.khz = khz;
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
            if (!pending.khz && pending.agc < 0 && pending.gains.empty()) return;
            std::swap(changes, pending);
            s = state;
        }
        s.error.clear();
        try {
            if (changes.khz) tuneReceiver(changes.khz);
            if (changes.agc >= 0)
                device.setGainMode(SOAPY_SDR_RX, 0, changes.agc != 0);
            for (const auto& item : changes.gains) {
                if (item.first.empty()) device.setGain(SOAPY_SDR_RX, 0, item.second);
                else device.setGain(SOAPY_SDR_RX, 0, item.first, item.second);
            }
        } catch (const std::exception& e) { s.error = e.what(); }
        // Drivers can round a request or adjust neighbouring stages.
        try {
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
        std::map<std::string, double> gains;
    };
    mutable std::mutex mutex;
    State state;
    Changes pending;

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
