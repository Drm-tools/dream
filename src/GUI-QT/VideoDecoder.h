// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "../datadecoding/VideoStream.h"
#include <QImage>
#include <memory>

namespace drmvideo {
struct Picture {
    QImage image;
    double displayAspect;
    uint64_t pts;
    Codec codec = Codec::VVC;
};

class Decoder {
public:
    static bool supports(Codec);
    Decoder();
    ~Decoder();
    Decoder(const Decoder&) = delete;
    Decoder& operator=(const Decoder&) = delete;
    // Called exclusively on the decode worker. A random access point starts
    // a new, independently decodable sequence even if the epoch repeats.
    std::vector<Picture> decode(AccessUnit& au, uint64_t frameTicks);
    void reset();
private:
    struct State;
    std::unique_ptr<State> state;
};
}
