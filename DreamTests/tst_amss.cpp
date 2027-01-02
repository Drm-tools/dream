// SPDX-License-Identifier: GPL-2.0-or-later
// Decode a generated AMSS signal with the modules of the AM receiver. The
// signal is made from ETSI TS 102 386, without any of Dream's AMSS code.
#include "../src/AMDemodulation.h"
#include "../src/AMSSDemodulation.h"
#include "../src/DrmReceiver.h"
#include "../src/InputResample.h"
#include "../src/SDC/SDC.h"
#include <cmath>
#include <cstdint>
#include <iostream>
#include <random>
#include <string>
#include <vector>

// CParameter calls these when a DRM multiplex changes. There is no receiver here.
void CDRMReceiver::InitsForNoDecBitsSDC() {}
void CDRMReceiver::InitsForMSC() {}
void CDRMReceiver::InitsForAudParam() {}
void CDRMReceiver::InitsForDataParam() {}

namespace {
const int rate = 48000;
const double bitRate = 46.875;
const double pi = 3.14159265358979323846;

typedef std::vector<int> Bits;

void append(Bits& bits, uint32_t value, int count)
{
    while (count--)
        bits.push_back((value >> count) & 1);
}

// Data entity group with one label entity (type 1), padding and CRC-16.
std::vector<uint8_t> labelGroup(const std::string& label)
{
    std::vector<uint8_t> group;
    group.push_back(uint8_t(label.size() << 1)); // body length, version flag 0
    group.push_back(0x10);                       // type 1, short ID 0, rfu 0
    group.insert(group.end(), label.begin(), label.end());
    while ((group.size() + 2) % 4)
        group.push_back(0);
    unsigned crc = 0xffff; // x^16 + x^12 + x^5 + 1, sent inverted as in DRM
    for (uint8_t byte : group) {
        crc ^= unsigned(byte) << 8;
        for (int i = 0; i < 8; ++i)
            crc = (crc & 0x8000 ? (crc << 1) ^ 0x1021 : crc << 1) & 0xffff;
    }
    crc ^= 0xffff;
    group.push_back(uint8_t(crc >> 8));
    group.push_back(uint8_t(crc));
    return group;
}

// 36 bits of payload and 11 check bits, x^11 + x^8 + x^6 + 1, plus offset word.
void appendBlock(Bits& out, const Bits& payload, unsigned offsetWord)
{
    unsigned check = 0;
    for (int bit : payload) {
        const bool feedback = ((check >> 10) & 1) != unsigned(bit);
        check = (check << 1) & 0x7ff;
        if (feedback)
            check ^= 0x141;
    }
    out.insert(out.end(), payload.begin(), payload.end());
    append(out, check ^ offsetWord, 11);
}

struct Station
{
    std::string label;
    uint32_t id;
    int language;
    int carrierMode;
};

// Send all segments of the data entity group, each after a block 1.
void appendStation(Bits& out, const Station& station, int version, int repeats)
{
    const std::vector<uint8_t> group = labelGroup(station.label);
    const int segments = int(group.size() / 4);
    for (int n = 0; n < repeats * segments; ++n) {
        const int segment = n % segments;
        Bits block1, block2;
        append(block1, version, 1);
        append(block1, station.carrierMode, 3);
        append(block1, segments - 1, 4);
        append(block1, station.language, 4);
        append(block1, station.id, 24);
        append(block2, segment, 4);
        for (int i = 0; i < 4; ++i)
            append(block2, group[4 * segment + i], 8);
        appendBlock(out, block1, 0x2d5); // 01011010101
        appendBlock(out, block2, 0x5ab); // 10110101011
    }
}

// Impulse response of a root raised cosine filter, cos(pi f t_d / 4) up to
// 2 / t_d as in RDS. The time is in bit periods.
double pulse(double t)
{
    const double d = 1 - 64 * t * t;
    return std::abs(d) < 1e-9 ? pi / 4 : std::cos(4 * pi * t) / d;
}

// Bi-phase signal: a 1 is a phase advance and then a retard, a 0 the opposite.
double biphase(const Bits& bits, double t)
{
    double sum = 0;
    const int now = int(std::floor(t));
    for (int k = now - 3; k <= now + 3; ++k) {
        if (k < 0 || k >= int(bits.size()))
            continue;
        const double x = pulse(t - k - 0.25) - pulse(t - k - 0.75);
        sum += bits[k] ? x : -x;
    }
    return sum;
}

// AM with a programme of two tones, the AMSS phase modulation and noise.
std::vector<double> modulate(const Bits& bits, double carrier, double clockError)
{
    const size_t size = size_t(bits.size() / bitRate * rate);
    std::vector<double> phase(size), signal(size);
    double peak = 0;
    for (size_t n = 0; n < size; ++n) {
        phase[n] = biphase(bits, double(n) / rate * bitRate * (1 + clockError));
        peak = std::max(peak, std::abs(phase[n]));
    }
    std::mt19937 random(1);
    for (size_t n = 0; n < size; ++n) {
        const double t = double(n) / rate;
        const double envelope = 1 + 0.4 * std::sin(2 * pi * 440 * t)
                                  + 0.3 * std::sin(2 * pi * 1250 * t);
        const double noise = random() / 4294967296.0 - 0.5;
        signal[n] = 8000 * (envelope * std::cos(2 * pi * carrier * t
                    + 20 * pi / 180 * phase[n] / peak) + 0.3 * noise);
    }
    return signal;
}

// Sample type of a receiver module, real or complex.
template<class TInput, class TOutput>
TInput inputType(const CReceiverModul<TInput, TOutput>&);

struct Result
{
    std::vector<Station> stations; // each change of the decoded data
    int badGroups = 0;             // groups with a wrong CRC
};

Result receive(const std::vector<double>& signal)
{
    typedef decltype(inputType(CAMSSPhaseDemod())) Sample;
    CParameter parameters;
    parameters.InitCellMapTable(RM_ROBUSTNESS_MODE_B, SO_3);
    const int blockSize = parameters.CellMappingTable.iSymbolBlockSize;

    CAMSSPhaseDemod phaseDemod;
    CInputResample resample;
    CAMSSExtractBits extractBits;
    CAMSSDecode decode;
    CSDCReceive sdc;
    sdc.SetSDCType(CSDCReceive::SDC_AMSS);

    CSingleBuffer<Sample> input(blockSize), phase;
    CCyclicBuffer<Sample> resampled;
    CCyclicBuffer<_BINARY> bits;
    CSingleBuffer<_BINARY> group;
    phaseDemod.SetInitFlag();
    resample.SetInitFlag();
    extractBits.SetInitFlag();
    decode.SetInitFlag();

    Result result;
    for (size_t start = 0; start + blockSize <= signal.size(); start += blockSize) {
        CVectorEx<Sample>* block = input.QueryWriteBuffer();
        for (int i = 0; i < blockSize; ++i)
            (*block)[i] = signal[start + i];
        input.Put(blockSize);

        bool enoughData = true;
        while (enoughData) {
            enoughData = phaseDemod.ProcessData(parameters, input, phase);
            enoughData |= resample.ProcessData(parameters, phase, resampled);
            enoughData |= extractBits.ProcessData(parameters, resampled, bits);
            enoughData |= decode.ProcessData(parameters, bits, group);
            const int size = group.GetFillLevel();
            if (size == 0)
                continue;
            if (sdc.SDCParam(group.Get(size), parameters) != CSDCReceive::SR_OK) {
                ++result.badGroups;
                continue;
            }
            const CService& service = parameters.Service[0];
            const Station station = {service.strLabel, service.iServiceID,
                                     service.iLanguage, parameters.iAMSSCarrierMode};
            if (result.stations.empty() || result.stations.back().label != station.label
                || result.stations.back().id != station.id)
                result.stations.push_back(station);
        }
    }
    return result;
}

bool equal(const Station& a, const Station& b)
{
    return a.label == b.label && a.id == b.id && a.language == b.language
        && a.carrierMode == b.carrierMode;
}

bool check(const char* name, double carrier, double clockError)
{
    // The second station replaces the first, with the version flag inverted.
    const std::vector<Station> sent = {{"Dream AMSS test", 0xE1C248, 5, 1},
                                       {"Second label", 0x4D1A37, 3, 2}};
    Bits bits;
    appendStation(bits, sent[0], 0, 5);
    appendStation(bits, sent[1], 1, 4);

    // While the station changes, the decoder passes on groups with segments of
    // both. The CRC rejects them, so badGroups is not 0, but no wrong station
    // may appear.
    const Result result = receive(modulate(bits, carrier, clockError));
    bool ok = result.stations.size() == sent.size();
    for (size_t i = 0; ok && i < sent.size(); ++i)
        ok = equal(result.stations[i], sent[i]);

    std::cout << name << ": " << (ok ? "ok" : "FAILED") << '\n';
    if (!ok) {
        std::cout << "  groups with a wrong CRC: " << result.badGroups << '\n';
        for (const Station& s : result.stations)
            std::cout << "  decoded \"" << s.label << "\", ID " << std::hex << s.id << std::dec
                      << ", language " << s.language << ", carrier mode " << s.carrierMode << '\n';
    }
    return ok;
}
}

int main()
{
    bool ok = check("12 kHz IF", 12000, 0);
    ok &= check("6 kHz IF, carrier 37.3 Hz high", 6037.3, 0);
    ok &= check("12 kHz IF, clock 50 ppm fast", 12000, 50e-6);
    ok &= check("12 kHz IF, clock 50 ppm slow", 12000, -50e-6);
    return ok ? 0 : 1;
}
