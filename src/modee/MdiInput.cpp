// SPDX-License-Identifier: GPL-2.0-or-later
#include "MdiInput.h"
#include "../MDI/MDISource.h"
#include "../util/CRC.h"
#include <map>
#include <thread>
#include <stdexcept>

namespace modee {
namespace {
using Bytes = std::vector<uint8_t>;
using Tags = std::map<std::string,Bytes>;

void require(bool ok, const char* reason)
{
    if (!ok) throw std::runtime_error(std::string("Mode E MDI: ")+reason);
}

uint32_t number(const Bytes& data, size_t pos, int count)
{
    uint32_t value = 0;
    while (count--) value = (value << 8) | data.at(pos++);
    return value;
}

// DCP AF. Validate the entire packet before allowing any tag to reach TX.
Tags unpack(const Bytes& af)
{
    require(af.size() >= 12 && af[0] == 'A' && af[1] == 'F' && af[9] == 'T'
            && number(af,2,4) == af.size()-12, "invalid AF header");
    const size_t end = af.size()-2;
    require((af[8]&0x70) == 0x10, "unsupported AF version");
    if (af[8]&128) {
        CCRC crc;
        crc.Reset(16);
        for (size_t i = 0; i < end; ++i) crc.AddByte(af[i]);
        require(crc.CheckCRC(number(af,end,2)), "AF CRC failed");
    }
    Tags tags;
    for (size_t pos = 10; pos < end;) {
        require(end-pos >= 8, "truncated tag header");
        const std::string name(af.begin()+pos,af.begin()+pos+4);
        const uint32_t bits = number(af,pos+4,4);
        pos += 8;
        require(!(bits%8) && bits/8 <= end-pos, "invalid tag length");
        require(tags.emplace(name,Bytes(af.begin()+pos,af.begin()+pos+bits/8)).second,
                "duplicate tag");
        pos += bits/8;
    }
    const auto& ptr = tags["*ptr"];
    require(ptr.size() == 8 && number(ptr,0,4) == 0x444d4449 && number(ptr,4,2) == 1
            && tags["robm"] == Bytes{4},
            "expected DMDI 1.0, robustness mode E");
    require(tags["dlfc"].size() == 4, "missing or invalid logical frame counter");
    return tags;
}

// TS 102 820 §5.1.4-5. The current type 0 and sdci describe the same
// multiplex, even when a second, future configuration is being announced.
void checkDescription(const Bytes& sdc, const Bytes& sdci)
{
    bool found = false;
    for (size_t p = 1; p < sdc.size()-2 && (sdc[p] >> 1);) {
        const size_t length = sdc[p] >> 1;
        require(p+2+length <= sdc.size()-2, "truncated SDC entity");
        if (!(sdc[p]&1) && !(sdc[p+1]&0xf0)) {
            require(!found && length+1 == sdci.size() &&
                    std::equal(sdci.begin(),sdci.end(),sdc.begin()+p+1),
                    "SDC multiplex description disagrees with sdci");
            found = true;
        }
        p += length+2;
    }
    require(found, "missing SDC multiplex description");
}

MdiSuperframe assemble(std::array<Tags,4>& group)
{
    MdiSuperframe sf;
    const auto& layout = group[0]["sdci"];
    require(layout.size() >= 4 && layout.size() <= 13 && layout.size()%3 == 1
            && !(layout[0]&0xf0), "invalid sdci");
    sf.protection = layout[0]&3;
    for (int f = 0; f < 4; ++f) {
        auto& tags = group[f];
        const auto& access = tags["fac_"];
        require(access.size() == 15 && !(access.back()&15), "invalid FAC alignment");
        auto& fac = sf.fac[f];
        for (uint8_t b : access) append(fac,b,8);
        fac.resize(116);
        require(validFAC(fac), "FAC CRC failed");
        fac.resize(108);
        const int id = (access[0] >> 5)&3;
        require((access[0]&0x9f) == 0x10 && fac[8] == fac[9] && fac[18] == (f&1)
                && (f == 0 ? id == 0 || id == 3 : id == (f == 3 ? 2 : 1)),
                "invalid Mode E FAC sequence");
        require(tags["sdci"] == layout &&
                std::equal(fac.begin()+8,fac.begin()+18,sf.fac[0].begin()+8),
                "multiplex changed inside a superframe");
        if (!f) {
            sf.qam16 = !fac[8];
            sf.robustSDC = fac[10];
            const auto& sdc = tags["sdc_"];
            require(sdc.size() == (sf.robustSDC ? 58 : 116) && !(sdc[0]&0xf0),
                    "invalid SDC size or alignment");
            append(sf.sdc,sdc[0],4);
            for (size_t i = 1; i < sdc.size(); ++i) append(sf.sdc,sdc[i],8);
            require(validSDC(sf.sdc,sf.robustSDC), "SDC CRC failed");
            sf.sdc.resize(sf.sdc.size()-16);
            checkDescription(sdc,layout);
        } else require(!tags.count("sdc_"), "unexpected SDC");

        auto& msc = sf.msc[f];
        const size_t capacity = muxBytes(sf.qam16,sf.protection)*8;
        for (size_t i = 0; i < 4; ++i) {
            const std::string name = "str"+std::to_string(i);
            if (i >= layout.size()/3) {
                require(tags[name].empty(), "undeclared stream");
                continue;
            }
            const unsigned length = number(layout,1+3*i,3);
            require(length <= 4095, "unequal protection is not supported");
            const auto& stream = tags[name];
            require(length && length == stream.size() && msc.size()+8*length <= capacity,
                    "invalid stream length or capacity");
            for (uint8_t b : stream) append(msc,b,8);
        }
        msc.resize(capacity,0);
    }
    return sf;
}
}

void readMdi(const std::string& origin, const std::atomic<bool>& stop, bool radio,
             const std::function<void(const MdiSuperframe&, std::optional<double>)>& emitFrame)
{
    CMDISource source;
    require(source.Open(origin), "cannot open input");
    struct Packet {
        Tags tags;
        std::chrono::steady_clock::time_point arrival;
    };
    std::map<uint32_t,Packet> pending;
    const bool live = radio && source.IsRealTime();
    CTxClock clock;
    bool synced = false, sent = false;
    uint32_t first = 0;
    Bytes af;
    while (!stop) {
        if (!source.ReadPacket(af,false)) {
            if (stop) return;
            if (source.IsRealTime()) {
                if (!synced) continue;
                throw std::runtime_error("Mode E MDI input timed out");
            }
            require(sent && pending.empty(), "empty or incomplete superframe");
            return;
        }
        auto tags = unpack(af);
        const uint32_t count = number(tags.at("dlfc"),0,4);
        if (!synced) {
            if (!tags.count("sdc_")) continue; // join a running multiplex
            synced = true;
            first = count;
        }
        // Unsigned distance works across the 32-bit counter rollover. Allow
        // one group of lookahead, and never splice across a missing frame.
        const uint32_t distance = count-first;
        if (distance >= 0x80000000u) continue;
        require(distance < 8, "missing logical frame");
        pending.emplace(count,Packet{std::move(tags),source.Arrived()});
        while (pending.count(first) && pending.count(first+1) &&
               pending.count(first+2) && pending.count(first+3)) {
            const auto arrival = pending.at(first+3).arrival;
            std::array<Tags,4> group;
            for (auto& frame : group) {
                frame = std::move(pending.at(first).tags);
                pending.erase(first++);
            }
            auto sf = assemble(group);
            if (live) {
                // Buffer two superframes before starting the SDR. The shared
                // TX clock takes one latency measurement every 400 ms.
                if (!sent) {
                    const auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(2);
                    while (!stop && source.Backlog() < 8) {
                        require(std::chrono::steady_clock::now() < deadline, "startup timeout");
                        std::this_thread::sleep_for(std::chrono::milliseconds(5));
                    }
                }
                if (stop) return;
                const auto age = std::chrono::steady_clock::now()-arrival;
                clock.Update(std::chrono::duration<double>(age).count());
            }
            emitFrame(sf,live ? std::optional<double>(clock.RateOffset()) : std::nullopt);
            sent = true;
        }
    }
}
}
