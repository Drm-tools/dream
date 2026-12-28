// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "SoapyTx.h"
#include "../util/Settings.h"

// Only explicit command-line arguments may select the RF output.
inline void loadSoapyTxCommand(SoapyTxConfig& config, const CSettings& s)
{
    config.device = s.Get("command", "sdr-tx");
    config.frequency = s.Get("command", "sdr-frequency");
    config.rate = s.Get("command", "sdr-rate");
    config.channel = s.Get("command", "sdr-channel", std::string("0"));
    config.gain = s.Get("command", "sdr-gain");
    config.gains = s.Get("command", "sdr-gains");
    config.levels->gainDb = s.Get("command", "sdr-sample-gain", _REAL(0));
    config.bandwidth = s.Get("command", "sdr-bandwidth");
    config.antenna = s.Get("command", "sdr-antenna");
    config.clock = s.Get("command", "sdr-clock");
    config.settings = s.Get("command", "sdr-settings");
}
