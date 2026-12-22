// Measure the transmit filter across a symbol boundary, before I/Q quantization.
#include "../src/util/Utilities.h"
#include "../src/tables/TableCarMap.h"
#include "../src/tables/TableDRMGlobal.h"
#include <algorithm>
#include <cmath>
#include <iostream>

namespace {
constexpr int rate = 48000;

bool check(CDRMBandpassFilt& filter, int offset, ESpecOcc occupancy, int mode)
{
    const int fftSize[] = {RMA_FFT_SIZE_N, RMB_FFT_SIZE_N, RMC_FFT_SIZE_N, RMD_FFT_SIZE_N};
    const int symbols[] = {RMA_NUM_SYM_PER_FRAME, RMB_NUM_SYM_PER_FRAME,
                           RMC_NUM_SYM_PER_FRAME, RMD_NUM_SYM_PER_FRAME};
    const int block = rate * 2 / 5 / symbols[mode]; // 400 ms frame
    const int firstCarrier = iTableCarrierKmin[occupancy][mode];
    const int lastCarrier = iTableCarrierKmax[occupancy][mode];
    const bool centered = offset == 0 && occupancy == SO_3;
    filter.Init(rate, block, offset, occupancy, CDRMBandpassFilt::FT_TRANSMITTER);
    CVector<_COMPLEX> input(block, 0.0);
    // Start the impulse at the end of one symbol so its response spans two.
    input[block - 1] = 1.0;
    filter.Process(input);
    CComplexVector taps(block);
    taps[0] = input[block - 1];
    input.Reset(0.0);
    filter.Process(input);
    for (int i = 1; i < block; ++i)
        taps[i] = input[i - 1];

    auto gain = [&](double hz) {
        _COMPLEX sum = 0.0;
        for (int i = 0; i < block; ++i)
            sum += taps[i] * std::polar(1.0, -2 * crPi * hz * i / rate);
        return std::abs(sum);
    };
    double peakImage = 0.0;
    for (int k = firstCarrier; k <= lastCarrier; ++k) {
        const double hz = offset + k * (double(rate) / fftSize[mode]);
        const double wanted = gain(hz);
        if (std::abs(wanted - (centered ? 1.0 : 0.5)) > 0.005) {
            std::cerr << "Unexpected gain at " << hz << " Hz: " << wanted << '\n';
            return false;
        }
        if (!centered)
            peakImage = std::max(peakImage, gain(-hz) / wanted);
    }
    if (!centered)
        std::cout << "Mode " << char('A' + mode) << ", SO_" << occupancy << ", "
                  << offset << " Hz IF, peak image " << 20 * std::log10(peakImage) << " dB\n";
    return peakImage <= std::pow(10.0, -70.0 / 20);
}
}

int main()
{
    CDRMBandpassFilt filter;
    for (int mode = 0; mode < NUM_ROBUSTNESS_MODES; ++mode) {
        for (auto occupancy : {SO_0, SO_1, SO_2, SO_3, SO_4, SO_5}) {
            if (iTableCarrierKmax[occupancy][mode] == 0)
                continue; // unsupported combination
            if (!check(filter, 6000, occupancy, mode))
                return 1;
        }
    }
    // Mode B at alternative IFs. At DC both signs contain wanted carriers.
    for (int offset : {7000, -6000, 0})
        if (!check(filter, offset, SO_3, 1))
            return 1;
    return 0;
}
