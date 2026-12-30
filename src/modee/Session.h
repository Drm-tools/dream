#pragma once
#include "Receiver.h"
#include "../SDC/audioparam.h"
#include <atomic>

class CSettings;
class SoapyRxControls;
class CWriteData;
class CParameter;
class CDataDecoder;
class CDataParam;
namespace modee {
CDataParam dataParams(const Packet&);
struct Progress {
    Status status;
    Multiplex mux;
    int fac = 0, sdc = 0, msc = 0, audio = 0, errors = 0, rate = 0;
    int selected = -1;
    int dataService = -1;
    unsigned dataMask = 0;
    CAudioParam audioParams;
    bool audioOK = false;
};
struct Options {
    explicit Options(const CSettings& settings);
    std::string file, radio, output, wav;
    int frequencyKHz, service;
    SoapyRxControls* sdrControls = nullptr;
    CParameter* parameters = nullptr;
    CDataDecoder* decoder = nullptr;
    bool evaluate = false;
    CWriteData* playback = nullptr; // GUI owns the selected audio device
};
struct Control {
    std::atomic<bool> stop{false};
    std::atomic<int> service{-1};
    std::function<void(const Progress&)> update;
};
int run(const Options&, Control&);
int console(const CSettings&);
}
