// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "Modulator.h"
#include <atomic>
#include <functional>
#ifdef HAVE_SDR_TX
#include "../sound/SoapyTx.h"
#endif

class CSettings;
namespace modee {
struct TxOptions {
    explicit TxOptions(const CSettings&);
    Programme service;
    std::string file, input, iqFile;
#ifdef HAVE_SDR_TX
    SoapyTxConfig radio;
#endif
};
struct TxControl {
    std::atomic<bool> stop{false};
    std::function<void(int,double)> progress;
};
void transmit(TxOptions options, TxControl& control);
int txConsole(const CSettings&);
}
