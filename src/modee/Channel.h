#pragma once

#include <complex>
#include <cstdint>
#include <vector>

namespace modee {
using Bits = std::vector<uint8_t>;
struct Cell {
    std::complex<float> value;
    float weight;
};
using Cells = std::vector<Cell>;
constexpr int MuxCells = 7460;

std::vector<int> permutation(int size, int multiplier);
bool validFAC(const Bits& bits);
bool validSDC(const Bits& bits, bool robust);
Bits decodeFAC(const Cells& cells);
Bits decodeSDC(const Cells& cells, bool robust);
Bits decodeMSC(const Cells& cells, bool qam16, int protectionA, int protectionB, int bytesA);

// Transmit a single equal-protection multiplex. Inputs exclude CRC and fill.
using SymbolsIQ = std::vector<std::complex<double>>;
SymbolsIQ encodeFAC(Bits bits);
SymbolsIQ encodeSDC(Bits bits, bool robust);
// Equal protection 4-QAM for a caller-supplied multiplex cell count.
// Byte interfaces exclude tail bits and partial-byte fill.
int msc4Bytes(int cells, int protection);
SymbolsIQ encodeMSC4(Bits bits, int cells, int protection);
Bits decodeMSC4(const Cells& cells, int protection);
int muxBytes(bool qam16, int protection);
SymbolsIQ encodeMSC(Bits bits, bool qam16, int protection);
}
