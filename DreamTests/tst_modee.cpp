// Independent channel vectors for ETSI ES 201 980 V4.3.1, clauses 6–8.
// No audio files, radios or other DRM implementations are needed.
#include "modee/Channel.h"
#include "modee/Waveform.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <numeric>
#include <stdexcept>
#include <string>

using namespace modee;

static void check(bool result, const char* message)
{
    if (!result) throw std::runtime_error(message);
}

static Bits randomize(Bits data)
{
    // x^9 + x^5 + 1, implemented as a sliding sequence of previous bits.
    Bits state(9,1);
    for (auto& bit : data) {
        size_t n = state.size();
        state.push_back(state[n-9] ^ state[n-5]);
        bit ^= state.back();
    }
    return data;
}

static void appendCRC(Bits& bits, int width, int polynomial)
{
    Bits input = bits;
    input.insert(width == 8 ? input.end() : input.begin(),4,0);
    int top = 1 << (width-1);
    unsigned crc = 2*top-1;
    for (auto b : input)
        crc = (crc << 1) ^ ((bool(crc & top) != bool(b)) ? polynomial : 0);
    for (; top; top /= 2) bits.push_back(!(crc & top));
}

// Use delays from figure 25 directly, with the six transmitted output
// sequences specified in table 27. The strings are generator indices.
static Bits encode(Bits data, std::vector<std::string> puncture, int t, bool fac = false, int remainder = 0)
{
    static const std::string taps[] = {"02356","01236","0146"};
    const size_t length = data.size();
    data.resize(length+6);
    Bits coded;
    for (int i = 0; i < int(data.size()); ++i) {
        auto outputs = puncture[i%puncture.size()];
        if (!fac && i >= int(length)) outputs = (i == int(length) && remainder) ? "012" : "01";
        for (char j : outputs) {
            uint8_t x = 0;
            for (char tap : taps[(j-'0')%3]) {
                int k = i-(tap-'0');
                if (k >= 0) x ^= data[k];
            }
            coded.push_back(x);
        }
    }
    int s = 1;
    while (s < int(coded.size())) s *= 2;
    Bits transmitted;
    for (int index = 0; transmitted.size() < coded.size(); index = (t*index+s/4-1)%s)
        if (index < int(coded.size())) transmitted.push_back(coded[index]);
    return transmitted;
}

static Cells modulate(const Bits& a, const Bits& b = {})
{
    check(a.size()%2 == 0 && (b.empty() || a.size() == b.size()),"level length");
    auto axis = [&](size_t i) {
        constexpr float levels[] = {3,-1,1,-3};
        if (b.empty()) return (a[i] ? -1.f : 1.f)/std::sqrt(2.f);
        return levels[2*a[i]+b[i]]/std::sqrt(10.f);
    };
    Cells cells;
    for (size_t i = 0; i < a.size(); i += 2)
        cells.push_back({{axis(i),axis(i+1)},1.f});
    return cells;
}

static Bits pattern(size_t count)
{
    Bits data;
    unsigned x = 7358;
    while (data.size() < count) {
        x = x*1664525u+1013904223u;
        data.push_back(x>>31);
    }
    return data;
}

static Cells received(const SymbolsIQ& symbols)
{
    Cells cells;
    for (auto v : symbols) cells.push_back({std::complex<float>(v),1.f});
    return cells;
}

int main()
{
    // Table 66 and §8.4.4. At s=37, k=22, n=1, m=9 and p=1.
    check(facCell(7,-86) && !facCell(7,-96),"FAC symbol 7");
    const auto pilots = references();
    const auto ref = std::find_if(pilots[37].begin(),pilots[37].end(),
                                  [](const auto& pilot) { return pilot.k == 22; });
    check(ref != pilots[37].end() &&
          std::abs(ref->inverse-std::polar(1/std::sqrt(2.),-Tau*(37+183+92)/1024)) < 1e-10,
          "gain reference symbol 37");
    auto order = permutation(MuxCells,5);
    check(order[0] == 0 && order[1] == 2047 && order[2] == 4090,"cell order");
    std::sort(order.begin(),order.end());
    for (int i = 0; i < MuxCells; ++i) check(order[i] == i,"cell permutation");

    Bits fac = pattern(108), raw = fac;
    appendCRC(raw,8,0x1d);
    auto cells = modulate(encode(randomize(raw),{"0123"},21,true));
    auto txFAC = received(encodeFAC(fac));
    for (size_t i = 0; i < cells.size(); ++i)
        check(std::abs(cells[i].value-txFAC.at(i).value) < 1e-6f,"FAC vector");
    cells[53].value *= -1.f;
    check(decodeFAC(cells) == fac,"FAC bit correction");
    raw.back() ^= 1;
    check(decodeFAC(modulate(encode(randomize(raw),{"0123"},21,true))).empty(),"bad FAC CRC");
    for (bool robust : {false,true}) {
        Bits sdc = pattern(robust ? 444 : 908);
        raw = sdc;
        appendCRC(raw,16,0x1021);
        raw.resize(robust ? 465 : 930);
        auto transmit = [&] { return modulate(encode(randomize(raw),{robust ? "0123" : "01"},21)); };
        check(decodeSDC(transmit(),robust) == sdc,"SDC coding");
        check(decodeSDC(received(encodeSDC(sdc,robust)),robust) == sdc,"SDC round trip");
        raw[104] ^= 1;
        check(decodeSDC(transmit(),robust).empty(),"bad SDC CRC");
    }

    // Private DRM30 profile. Tables 41 and 42 supply the cell counts
    // for A10, A20, B10 and B20. Use the four Mode E 4-QAM EEP rates.
    constexpr int frames[][5] = {
        {2959,184,246,295,369}, {6118,382,509,611,764},
        {2337,145,194,233,291}, {4774,298,397,476,596}
    };
    for (const auto& frame : frames) for (int p = 0; p < 4; ++p) {
        const int n = frame[0];
        check(msc4Bytes(n,p) == frame[p+1],"DRM30 4-QAM byte capacity");
        auto data = pattern(8*frame[p+1]);
        auto grid = received(encodeMSC4(data,n,p));
        check(int(grid.size()) == n,"DRM30 4-QAM cell count");
        if (p == 3) {
            data.resize(n-6);
            const auto refCells = modulate(encode(randomize(data),{"01"},21));
            for (int i = 0; i < n; ++i)
                check(std::abs(grid[i].value-refCells[i].value) < 1e-6f,"rate 1/2 vector");
            data.resize(8*frame[p+1]);
        }
        grid[n/2].value *= -1.f;
        check(decodeMSC4(grid,p) == data,"DRM30 4-QAM bit correction");
    }

    // Annex J.5 capacities. Zero coded bits give the PRBS at the output.
    constexpr int sizes[][4] = {{3727,4969,5962,7454},{9938,12243,14907,18635}};
    for (int q : {0,1}) for (int p = 0; p < 4; ++p) {
        check(muxBytes(q,p) == sizes[q][p]/8,"MSC byte capacity");
        auto payload = pattern(8*muxBytes(q,p));
        auto decoded = decodeMSC(received(encodeMSC(payload,q,p)),q,0,p,0);
        payload.resize(sizes[q][p]);
        check(decoded == payload,"MSC round trip with fill bits");
        Bits zero(2*MuxCells);
        auto grid = modulate(zero,q ? zero : Bits{});
        check(decodeMSC(grid,q,0,p,0) == randomize(Bits(sizes[q][p])),"MSC capacity");
        check(decodeMSC(grid,q,0,p,9999).empty(),"oversized part A");
    }
    auto data = pattern(14907);
    auto bits = randomize(data);
    auto split = bits.begin()+4969;
    // 14908 modulo 3 is 1. Add b2 to the first tail symbol of both levels.
    auto first = encode(Bits(bits.begin(),split),{"012"},13,false,1);
    auto last = encode(Bits(split,bits.end()),{"01","0"},21,false,1);
    check(decodeMSC(modulate(first,last),true,0,2,0) == data,"16-QAM level recovery");
    std::cout << "Mode E channel tests passed\n";
}
