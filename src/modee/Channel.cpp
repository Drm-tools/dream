#include "Channel.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

namespace modee {
// ETSI ES 201 980 V4.3.1, 7.3.3 and 7.6. Permutation maps received
// positions to the original codeword (or multiplex frame) positions.
std::vector<int> permutation(int size, int multiplier)
{
    int modulus = 1;
    while (modulus < size) modulus *= 2;
    std::vector<int> map(size);
    int index = 0;
    for (auto& i : map) {
        i = index;
        do {
            index = (multiplier * index + modulus / 4 - 1) & (modulus - 1);
        } while (index >= size);
    }
    return map;
}

namespace {
// Table 27. Each mask selects transmitted mother-code outputs, LSB first.
// Mode E needs six outputs for rate 1/6, including repeats of b0..b2.
struct Rate {
    int x, y;
    uint8_t masks[4];
};
constexpr Rate r16{1,6,{63}}, r14{1,4,{15}}, r13{1,3,{7}}, r25{2,5,{7,3}},
               r12{1,2,{3}}, r47{4,7,{3,5,3,1}}, r23{2,3,{3,1}}, r34{3,4,{3,1,1}};
constexpr Rate qpsk[] = {r14,r13,r25,r12};
constexpr Rate qam[] = {r16,r14,r13,r12};
constexpr Rate second[] = {r12,r47,r23,r34};
constexpr int lcm16[] = {6,28,3,4};

// Table 28. Only remainders 0..6 occur with the Mode E rates.
constexpr int extra[] = {0,1,9,11,27,31,63};

struct Level {
    Bits masks;
    std::vector<int> map;
    int highBits;

    Level(int size, int high, Rate a, Rate b, int t, bool fac = false)
        : map(permutation(high,t)), highBits(high / a.y * a.x)
    {
        for (int i : permutation(size-high,t)) map.push_back(high+i);
        const int low = size - high - (fac ? 0 : 12);
        for (int i = 0; i < highBits; ++i) masks.push_back(a.masks[i % a.x]);
        for (int i = 0; i < low / b.y * b.x; ++i) masks.push_back(b.masks[i % b.x]);
        if (!fac)
            for (int i = 0; i < 6; ++i)
                masks.push_back((extra[low % b.y] >> i) & 1 ? 7 : 3);
    }
};

constexpr int parity(int x)
{
    x ^= x >> 4;
    x ^= x >> 2;
    return (x ^ (x >> 1)) & 1;
}

constexpr int symbol(int reg)
{
    return parity(reg & 0155) | (parity(reg & 0117) << 1) | (parity(reg & 0123) << 2);
}

// Shared by the modulator and the decoder's multistage feedback.
// Every level terminates with six zero input bits.
Bits encode(const Level& level, const uint8_t* bits)
{
    Bits coded(level.map.size()), transmitted(level.map.size());
    size_t pos = 0;
    int state = 0;
    for (size_t i = 0; i < level.masks.size(); ++i) {
        state = ((state << 1) | (i+6 < level.masks.size() ? bits[i] : 0)) & 127;
        for (int j = 0; j < 6; ++j)
            if ((level.masks[i] >> j) & 1) coded[pos++] = (symbol(state) >> (j%3)) & 1;
    }
    for (size_t i = 0; i < coded.size(); ++i) transmitted[i] = coded[level.map[i]];
    return transmitted;
}

// Soft-input Viterbi. Keep one predecessor bit per state and step.
// A changed oldest register bit complements all three distinct outputs.
Bits decode(const Level& level, const std::vector<float>& metric, Bits* decisions = nullptr)
{
    std::vector<float> soft(metric.size());
    for (size_t i = 0; i < metric.size(); ++i) soft[level.map[i]] = metric[i];
    std::array<float,64> prev, next;
    prev.fill(-std::numeric_limits<float>::infinity());
    prev[0] = 0;
    std::vector<uint64_t> path(level.masks.size());
    size_t pos = 0;
    for (size_t i = 0; i < path.size(); ++i) {
        float w[3] = {};
        for (int j = 0; j < 6; ++j)
            if ((level.masks[i] >> j) & 1) w[j%3] += soft[pos++];
        float scores[8];
        for (int k = 0; k < 8; ++k)
            scores[k] = (k&1 ? -w[0] : w[0]) + (k&2 ? -w[1] : w[1]) + (k&4 ? -w[2] : w[2]);
        for (int state = 0; state < 64; ++state) {
            const float s = scores[symbol(state)];
            const float a = prev[state/2] + s, b = prev[state/2+32] - s;
            next[state] = std::max(a,b);
            if (b > a) path[i] |= uint64_t(1) << state;
        }
        prev = next;
    }
    Bits bits(path.size());
    int state = 0;
    for (size_t i = path.size(); i-- > 0;) {
        bits[i] = state & 1;
        state = (state >> 1) | (((path[i] >> state) & 1) << 5);
    }
    if (decisions) *decisions = encode(level,bits.data());
    bits.resize(bits.size()-6);
    return bits;
}

void disperse(Bits& bits)
{
    unsigned reg = 511;
    for (auto& bit : bits) {
        reg = (reg << 1) | (((reg >> 4) ^ (reg >> 8)) & 1);
        bit ^= reg & 1;
    }
}

Bits decodeQPSK(const Cells& cells, const Level& level)
{
    std::vector<float> metric;
    for (const Cell& c : cells) {
        metric.push_back(c.value.real()*c.weight);
        metric.push_back(c.value.imag()*c.weight);
    }
    Bits bits = decode(level,metric);
    disperse(bits);
    return bits;
}

// Annex D, including the implicit zero nibble after FAC or before SDC.
int calculateCRC(const Bits& bits, int count, int width, int poly)
{
    const int mask = (1 << width)-1;
    int crc = mask;
    for (int i = 0; i < count+4; ++i) {
        int p = width == 8 ? i : i-4;
        int bit = (p >= 0 && p < count) ? bits[p] : 0;
        crc = ((crc << 1) & mask) ^ ((bit ^ (crc >> (width-1))) ? poly : 0);
    }
    return crc ^ mask;
}

bool checkCRC(const Bits& bits, int count, int width, int poly)
{
    int received = 0;
    for (int i = 0; i < width; ++i) received = 2*received+bits[count+i];
    return calculateCRC(bits,count,width,poly) == received;
}
}

bool validFAC(const Bits& bits)
{
    return bits.size() == 116 && checkCRC(bits,108,8,0x1d);
}

bool validSDC(const Bits& bits, bool robust)
{
    const int count = robust ? 444 : 908;
    return int(bits.size()) == count+16 && checkCRC(bits,count,16,0x1021);
}

Bits decodeFAC(const Cells& cells)
{
    if (cells.size() != 244) return {};
    Bits bits = decodeQPSK(cells,Level(488,0,r14,r14,21,true));
    if (!checkCRC(bits,108,8,0x1d)) return {};
    bits.resize(108);
    return bits;
}

Bits decodeSDC(const Cells& cells, bool robust)
{
    if (cells.size() != 936) return {};
    Bits bits = decodeQPSK(cells,Level(1872,0,r12,robust ? r14 : r12,21));
    const int count = 4+8*(robust ? 55 : 113);
    if (!checkCRC(bits,count,16,0x1021)) return {};
    bits.resize(count);
    return bits;
}

Bits decodeMSC(const Cells& cells, bool qam16, int a, int b, int bytesA)
{
    if (cells.size() != MuxCells || a < 0 || a > 3 || b < 0 || b > 3 ||
        bytesA < 0 || bytesA > MuxCells) return {};
    // 7.2.1.1. Round the high protection region up to whole puncturing periods.
    const Rate* first = qam16 ? qam : qpsk;
    const int unit = qam16 ? lcm16[a] : first[a].y;
    int capacity = 2*unit / first[a].y * first[a].x;
    if (qam16) capacity += 2*unit / second[a].y * second[a].x;
    const int high = 2*unit*((8*bytesA+capacity-1)/capacity);
    constexpr int size = 2*MuxCells;
    if (high > size-40) return {};
    Level l0(size,high,first[a],first[b],qam16 ? 13 : 21);
    if (!qam16) return decodeQPSK(cells,l0);

    // 16-QAM on each axis is (1-2*b0) + 2*(1-2*b1), scaled by sqrt(10).
    // First marginalize the unknown sign, then condition on re-encoded levels.
    Level l1(size,high,second[a],second[b],21);
    Bits c0,c1,d0,d1;
    std::vector<float> metric(size);
    for (int pass = 0; pass < 2; ++pass) {
        for (int level = 0; level < 2; ++level) {
            for (int i = 0; i < size; ++i) {
                const auto& c = cells[i/2];
                float x = (i%2 ? c.value.imag() : c.value.real()) * std::sqrt(10.f);
                if (level) x -= 1-2*c0[i];
                else if (pass) x -= 2-4*c1[i];
                else x -= 2.f*std::clamp(x,-1.f,1.f);
                metric[i] = x*c.weight;
            }
            if (level) d1 = decode(l1,metric,&c1);
            else d0 = decode(l0,metric,&c0);
        }
    }
    Bits bits(d0.begin(),d0.begin()+l0.highBits);
    bits.insert(bits.end(),d1.begin(),d1.begin()+l1.highBits);
    bits.insert(bits.end(),d0.begin()+l0.highBits,d0.end());
    bits.insert(bits.end(),d1.begin()+l1.highBits,d1.end());
    disperse(bits);
    return bits;
}

namespace {
SymbolsIQ constellation(const Bits& first, const Bits& second = {})
{
    auto axis = [&](size_t i) {
        int value = 1-2*first[i];
        if (second.empty()) return value/std::sqrt(2.);
        return (value+2-4*second[i])/std::sqrt(10.);
    };
    SymbolsIQ cells(first.size()/2);
    for (size_t i = 0; i < cells.size(); ++i)
        cells[i] = {axis(2*i),axis(2*i+1)};
    return cells;
}

SymbolsIQ control(Bits& bits, const Level& level, int width, int polynomial)
{
    const int crc = calculateCRC(bits,int(bits.size()),width,polynomial);
    for (int i = width-1; i >= 0; --i) bits.push_back((crc >> i) & 1);
    bits.resize(level.masks.size()-6);
    disperse(bits);
    return constellation(encode(level,bits.data()));
}
}

SymbolsIQ encodeFAC(Bits bits)
{
    if (bits.size() != 108) throw std::invalid_argument("Invalid Mode E FAC length");
    return control(bits,Level(488,0,r14,r14,21,true),8,0x1d);
}

SymbolsIQ encodeSDC(Bits bits, bool robust)
{
    if (bits.size() != (robust ? 444 : 908)) throw std::invalid_argument("Invalid Mode E SDC length");
    return control(bits,Level(1872,0,r12,robust ? r14 : r12,21),16,0x1021);
}

int msc4Bytes(int cells, int p)
{
    if (cells < 20 || cells > MuxCells || p < 0 || p > 3)
        throw std::invalid_argument("Invalid 4-QAM multiplex");
    const Rate r = qpsk[p];
    return (2*cells-12)/r.y*r.x/8;
}

SymbolsIQ encodeMSC4(Bits bits, int cells, int p)
{
    if (int(bits.size()) != 8*msc4Bytes(cells,p))
        throw std::invalid_argument("Invalid 4-QAM multiplex size");
    Level level(2*cells,0,r12,qpsk[p],21);
    bits.resize(level.masks.size()-6);
    disperse(bits);
    return constellation(encode(level,bits.data()));
}

Bits decodeMSC4(const Cells& cells, int p)
{
    const int count = int(cells.size());
    const int length = 8*msc4Bytes(count,p);
    Bits bits = decodeQPSK(cells,Level(2*count,0,r12,qpsk[p],21));
    bits.resize(length);
    return bits;
}

int muxBytes(bool qam16, int p)
{
    if (p < 0 || p > 3) throw std::invalid_argument("Mode E protection must be 0 to 3");
    auto capacity = [](Rate r) { return (2*MuxCells-12)/r.y*r.x; };
    return qam16 ? (capacity(qam[p])+capacity(second[p]))/8 : msc4Bytes(MuxCells,p);
}

SymbolsIQ encodeMSC(Bits bits, bool qam16, int p)
{
    if (!qam16) return encodeMSC4(std::move(bits),MuxCells,p);
    if (int(bits.size()) != 8*muxBytes(qam16,p))
        throw std::invalid_argument("Invalid Mode E multiplex size");
    const int size = 2*MuxCells;
    Level first(size,0,r12,qam[p],13);
    const auto split = first.masks.size()-6;
    Level last(size,0,r12,second[p],21);
    bits.resize(split+last.masks.size()-6);
    disperse(bits);
    return constellation(encode(first,bits.data()),encode(last,bits.data()+split));
}
}
