// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "Channel.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace modee {
constexpr int SampleRate = 192000;
using IQ = std::complex<double>;
// ETSI ES 201 980 V4.3.1, clause 8. At 192 kHz a symbol is 432+48
// samples. Mode E uses all 213 carriers, including k=0.
constexpr int N = 432, Guard = 48, Symbol = N+Guard, Symbols = 40;
constexpr int Frame = Symbols*Symbol, Edge = 106, Carriers = 2*Edge+1;
constexpr double Tau = 6.283185307179586;

struct Pilot {
    int k;
    IQ inverse;
};
using Pilots = std::array<std::vector<Pilot>,Symbols>;

inline Pilots references()
{
    // Section 8.4.4.3.6. Use signed p, also on the negative carriers.
    constexpr int R[4][10] = {
        {39,118,197,276,354,433,39,118,197,276},
        {37,183,402,37,183,402,37,183,402,37},
        {110,329,475,110,329,475,110,329,475,110},
        {79,158,236,315,394,473,79,158,236,315}};
    constexpr int Z[4][10] = {
        {473,394,315,236,158,79,0,0,0,0},
        {183,914,402,37,475,841,768,768,987,183},
        {549,622,475,110,37,622,256,768,329,549},
        {79,158,236,315,394,473,158,315,473,630}};
    constexpr int Q[4][10] = {
        {329,489,894,419,607,519,1020,942,817,939},
        {824,1023,74,319,225,207,348,422,395,92},
        {959,379,7,738,500,920,440,727,263,733},
        {907,946,924,91,189,133,910,804,1022,433}};
    Pilots pilots;
    for (int s = 0; s < Symbols; ++s) {
        const int n = s%4, m = s/4;
        for (int p = -8; p <= 8; ++p) {
            const int k = 2+4*n+16*p;
            if (std::abs(k) > Edge) continue;
            const int phase = p*p*R[n][m]+p*Z[n][m]+Q[n][m];
            const double amplitude = std::abs(k) >= 102 ? 2 : std::sqrt(2.);
            pilots[s].push_back({k,std::polar(1/amplitude,-Tau*phase/1024)});
        }
    }
    return pilots;
}

constexpr int timeCarriers[] = {-80,-79,-77,-53,-52,-51,-32,-31,12,13,14,21,22,23,40,41,42,67,68,79,80};

inline bool reference(int f, int s, int k)
{
    // Tables 57, 58 and 61. AFS only occupies two symbols per superframe.
    if (s == 0 && std::binary_search(std::begin(timeCarriers),std::end(timeCarriers),k)) return true;
    if (((f == 0 && s == 4) || (f == 3 && s == 39)) && (k-2)%4 == 0) return true;
    return (k-2-4*(s%4))%16 == 0;
}

inline bool facCell(int s, int k)
{
    constexpr int first[] = {-82,-78,-90,-86}; // Table 66
    return s >= 5 && s <= 26 && k >= first[s%4] && k <= (s == 26 ? -58 : 90)
           && (k-first[s%4])%16 == 0;
}
}
