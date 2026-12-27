#pragma once
#include "Channel.h"
#include <array>
#include <functional>
#include <memory>
#include <string>

namespace modee {
constexpr int SampleRate = 192000;
using IQ = std::complex<double>;
struct Service {
    int id = -1;
    int stream = -1;
    std::string label;
    Bits audioParams;
};
struct Stream {
    int high = 0, low = 0;
};
struct Multiplex {
    bool qam16 = false;
    int protectionA = 0, protectionB = 0;
    std::array<Service,4> services;
    std::array<Stream,4> streams;
};
struct Status {
    int frame = -1; // 0..3, or -1 on loss of FAC
    bool inverted = false, sdc = false;
    double offsetHz = 0;
};

// One status report per RF frame. Multiplex callbacks start after
// synchronization, a valid multiplex description and deinterleaving.
class Receiver {
public:
    using Report = std::function<void(const Status&, const Multiplex&)>;
    using Payload = std::function<void(int, const Bits&, const Multiplex&)>;
    Receiver(Report report, Payload payload);
    ~Receiver();
    void feed(const IQ* samples, size_t count);
private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
}
