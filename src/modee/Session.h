#pragma once
#include "Receiver.h"
#include <atomic>

class CSettings;
namespace modee {
struct Progress {
    Status status;
    Multiplex mux;
    int fac = 0, sdc = 0, msc = 0, audio = 0, errors = 0, rate = 0;
    int selected = -1;
};
struct Options {
    explicit Options(const CSettings& settings);
    std::string file, radio, output, wav;
    int frequencyKHz, service;
};
struct Control {
    std::atomic<bool> stop{false};
    std::atomic<int> service{-1};
    std::function<void(const Progress&)> update;
};
int run(const Options&, Control&);
int console(const CSettings&);
}
