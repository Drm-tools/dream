// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

class CSettings;
class CParameter;
class CAudioParam;
namespace video_tx {
struct Monitor {
    std::mutex lock;
    std::vector<uint8_t> preview;
    std::string status;
    std::atomic<int> level{-100};
};
struct Options {
    enum class Source { File, Stream, Camera };
    enum class Codec { HEVC, VVC, LegacyVVC };
    static unsigned reserve(Codec c) { return c == Codec::HEVC ? 0 : 10; }
    static int initialQp(Codec c, bool wide)
    {
        return c == Codec::HEVC ? (wide ? 36 : 47) : (wide ? 43 : 50);
    }
    Codec codec = Codec::LegacyVVC;
    bool customBuffer = false, xhe = false;
    Source source = Source::File;
    std::string path, microphone = "default";
    unsigned width = 336, height = 188, pictures = 30; // per two seconds
    unsigned aspectX = 16, aspectY = 9, buffer = 10;
    int qp = 43;
    bool loop = false;
    std::shared_ptr<Monitor> monitor;
    bool enabled() const { return !path.empty(); }
};
Options fromSettings(const CSettings&);
struct Plan {
    int audioBytes, packets;
    int dataBytes() const { return packets * 124; }
};
Plan allocation(bool modeE, int bytes, bool xhe = false);
class Programme {
public:
    Programme(const Options&, bool modeE, int bytes, std::atomic<bool>& stop);
    ~Programme();
    const CAudioParam& audio() const;
    Plan plan() const;
    void configure(CParameter&);
    enum class Clock { System, SDR };
    void start(Clock clock);
    // One encoded MSC logical frame, with audio first and fill last.
    std::vector<uint8_t> next();
    bool finished() const;
private:
    struct State;
    std::unique_ptr<State> state;
};
}
