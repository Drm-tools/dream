#include "../src/sound/SoapyRxControls.h"
#include <cassert>
#include <cmath>
#include <iostream>
#include <stdexcept>

class TestRadio : public SoapySDR::Device
{
public:
    bool agc = true, stages = true;
    double gain = 8, ppm = 0;
    bool hasFrequencyCorrection(int, size_t) const override { return stages; }
    double getFrequencyCorrection(int, size_t) const override { return ppm; }
    void setFrequencyCorrection(int, size_t, double value) override { ppm = std::round(value); }
    int writes = 0;
    SoapySDR::RangeList ranges;
    SoapySDR::RangeList getSampleRateRange(int, size_t) const override { return ranges; }
    std::vector<double> listSampleRates(int, size_t) const override { return {48000, 192000, 768000}; }
    bool hasGainMode(int, size_t) const override { return stages; }
    bool getGainMode(int, size_t) const override { return agc; }
    void setGainMode(int, size_t, bool value) override { agc = value; }
    std::vector<std::string> listGains(int, size_t) const override
    {
        if (stages) return {"IF", "fixed"};
        return {};
    }
    SoapySDR::Range getGainRange(int, size_t, const std::string& name) const override
    {
        return name == "IF" ? SoapySDR::Range(0, 40, 2) : SoapySDR::Range(0, 0);
    }
    SoapySDR::Range getGainRange(int, size_t) const override { return {-20, 10}; }
    double getGain(int, size_t, const std::string&) const override { return gain; }
    double getGain(int, size_t) const override { return gain; }
    void setGain(int dir, size_t ch, const std::string& name, double value) override
    {
        assert(dir == SOAPY_SDR_RX && ch == 0 && name == "IF" && !agc);
        if (value == 30) throw std::runtime_error("Rejected");
        ++writes;
        gain = 2 * std::floor(value / 2);
    }
    void setGain(int, size_t, double value) override { ++writes; gain = value; }
};

int main()
{
    SoapyRxControls controls;
    TestRadio radio;
    int khz = 0;
    auto apply = [&] { controls.apply(radio, [&](int n) { khz = n; }); };
    // A discrete driver and a stepped driver, with unavailable rates
    // below the DSP bandwidth, duplicate entries and off-grid presets.
    auto rates = SoapyRxControls::sampleRates(radio, 192000);
    assert((rates.presets == std::vector<int>{192000, 768000}));
    radio.ranges = {{24000, 24000}, {125000, 500000, 125000}, {500000, 500000}};
    rates = SoapyRxControls::sampleRates(radio, 192000);
    assert((rates.presets == std::vector<int>{250000, 500000}));
    controls.open(radio, 250000, 192000, rates);
    auto s = controls.snapshot();
    assert(s.hasCorrection && s.correction == 0);
    controls.setCorrection(s.generation, 88.8);
    assert(radio.ppm == 0);
    apply();
    assert(radio.ppm == 89 && controls.snapshot().correction == 89);
    assert(s.sampleRate == 250000 && s.outputRate == 192000);
    assert(controls.setRate(s.generation, 375000)); // on the grid, outside the presets
    assert(controls.takeRate() == 375000);
    assert(!controls.setRate(s.generation, 125000)); // below DSP rate
    assert(!controls.setRate(s.generation, 384000));
    assert(!controls.takeRate());
    controls.setRate(s.generation, 500000);
    assert(controls.takeRate() == 500000 && !controls.takeRate());
    controls.setRate(s.generation, 500000);
    assert(s.active && s.hasAgc && s.agc && s.gains.size() == 1);
    assert(s.gains[0].step == 2 && s.gains[0].value == 8);
    controls.setGain(s.generation, "IF", 20);
    apply();
    assert(!khz && !radio.writes);
    controls.setAgc(s.generation, false);
    apply();
    controls.tune(s.generation, 145300);
    controls.setGain(s.generation, "IF", 14);
    controls.setGain(s.generation, "IF", 17);
    controls.setGain(s.generation, "IF", 45);
    assert(!khz && !radio.writes);
    apply();
    assert(khz == 145300 && radio.writes == 1 && controls.snapshot().gains[0].value == 16);
    controls.setGain(s.generation, "IF", 30);
    apply();
    assert(controls.snapshot().error == "Rejected" && controls.snapshot().active);
    controls.tune(s.generation, 9470);
    controls.close();
    assert(!controls.snapshot().active);
    radio.stages = false;
    controls.open(radio);
    controls.setRate(s.generation, 500000);
    assert(!controls.takeRate());
    controls.tune(s.generation, 7155);
    apply();
    assert(khz == 145300);
    s = controls.snapshot();
    assert(!s.hasCorrection);
    controls.setCorrection(s.generation, 10);
    apply();
    assert(radio.ppm == 89);
    assert(!s.hasAgc && s.gains.size() == 1 && s.gains[0].name.empty());
    controls.setGain(s.generation, "", -12);
    apply();
    assert(radio.gain == -12 && radio.writes == 2);
    radio.ranges = {{225001, 300000}, {900001, 3200000}};
    rates = SoapyRxControls::sampleRates(radio, 192000);
    controls.open(radio, 1000000, 192000, rates);
    s = controls.snapshot();
    assert(!controls.setRate(s.generation, 900000)); // RTL-SDR rate gap
    assert(!controls.setRate(s.generation, 3200001));
    assert(!controls.takeRate());
    assert(controls.setRate(s.generation, 1024000));
    assert(controls.takeRate() == 1024000);
    assert(controls.setRate(s.generation, 225001));
    assert(controls.takeRate() == 225001);
    controls.close();
    assert(!controls.setRate(s.generation, 1024000));
    std::cout << "SoapySDR RX controls passed\n";
}
