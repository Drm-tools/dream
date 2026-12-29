// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "TxSpectrumTap.h"
#include "../matlib/MatlibStdToolbox.h"
#include <vector>

// FFT analysis runs on the display side of the sample tap.
class TxSpectrum {
public:
    void analyze(const TxSpectrumTap::Frame& frame);

    double binHz = 0, firstHz = 0, occupiedHz = 0, peakDb = 0;
    std::vector<double> dbfs;

private:
    CFftPlans fft;
    std::vector<double> window;
};
