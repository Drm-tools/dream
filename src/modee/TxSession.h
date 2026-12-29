// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "Modulator.h"
#include "AudioOptions.h"
#ifdef HAVE_DRTV_TX
#include "../drtv/VideoTx.h"
#endif
#include <atomic>
#include <functional>
#ifdef HAVE_SDR_TX
#include "../sound/SoapyTx.h"
#endif

class CSettings;
namespace modee {
struct AudioPlan {
    Profile codec;
    int bytes; // signalled stream size per 100 ms
    int overhead;
    int bitrate;
    int maximum;
    std::string error;
};
AudioPlan planAudio(const Programme&, const AudioOptions&);

struct TxOptions {
    explicit TxOptions(const CSettings&);
    Programme service;
#ifdef HAVE_DRTV_TX
    video_tx::Options video;
#endif
    AudioOptions audio;
    std::string audioStream; // transient HTTP(S) AAC source, never saved to Dream.ini
    std::string file, input, iqFile, slide, mdi;
#ifdef HAVE_SDR_TX
    SoapyTxConfig radio;
#endif
};
struct TxControl {
    std::atomic<bool> stop{false};
    std::atomic<int> left{-100}, right{-100};
    std::atomic<unsigned> underruns{0}, mdiFrames{0};
    std::atomic<int> qam{0}, protection{0};
};
void transmit(TxOptions options, TxControl& control);
int txConsole(const CSettings&);
}
