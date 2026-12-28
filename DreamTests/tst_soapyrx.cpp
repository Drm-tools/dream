#include "../src/sound/SoapyRxControls.h"
#include <cassert>
#include <cmath>
#include <iostream>
#include <stdexcept>

class TestRadio : public SoapySDR::Device
{
public:
    bool agc = true, stages = true;
    double gain = 8;
    int writes = 0;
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
    controls.open(radio);
    auto s = controls.snapshot();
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
    controls.tune(s.generation, 7155);
    apply();
    assert(khz == 145300);
    s = controls.snapshot();
    assert(!s.hasAgc && s.gains.size() == 1 && s.gains[0].name.empty());
    controls.setGain(s.generation, "", -12);
    apply();
    assert(radio.gain == -12 && radio.writes == 2);
    std::cout << "SoapySDR RX controls passed\n";
}
