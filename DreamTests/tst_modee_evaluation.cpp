// SPDX-License-Identifier: GPL-2.0-or-later
#include "modee/Evaluation.h"
#include "modee/Modulator.h"
#include "modee/Receiver.h"
#include <stdexcept>

using namespace modee;

static void check(bool result, const char* message)
{
    if (!result) throw std::runtime_error(message);
}

// Use external signalling to change the optional label without changing
// the multiplex. The normal transmitter deliberately rejects bad labels.
static void videoMetadata()
{
    MdiSuperframe sf;
    sf.qam16 = true;
    const int identity[] = {0,1,1,2};
    for (int f = 0; f < 4; ++f) {
        auto& fac = sf.fac[f];
        append(fac,identity[f],3);
        append(fac,1,1); // Mode E
        append(fac,0,7); // 16-QAM, normal SDC
        append(fac,4,4); // one audio service
        append(fac,(f%2)<<1,5);
        for (int i = 0; i < 2; ++i) {
            append(fac,0xd00001,24);
            append(fac,0,20);
        }
        sf.msc[f].resize(8*muxBytes(true,0));
    }
    Modulator tx;
    Multiplex mux;
    int blocks = 0;
    Receiver rx([&](const Status& status, const Multiplex& received) {
        if (status.sdc) { mux = received; ++blocks; }
    }, [](int, const Bits&, const Multiplex&) {});

    auto send = [&](std::initializer_list<int> data, int flags = 0) {
        sf.sdc.clear();
        append(sf.sdc,0,4);
        append(sf.sdc,6,7); // type 0, audio and video
        append(sf.sdc,0,9);
        append(sf.sdc,100,24);
        append(sf.sdc,muxBytes(true,0)-100,24);
        append(sf.sdc,1+data.size(),7);
        append(sf.sdc,0x51,9); // type 5, short ID 0, stream 1
        append(sf.sdc,flags,8);
        for (int byte : data) append(sf.sdc,byte,8);
        append(sf.sdc,0x0490,16); // type 9, audio on stream 0
        append(sf.sdc,0x2380,16);
        sf.sdc.resize(908);
        const int before = blocks;
        for (int n = 0; n < 3 && before == blocks; ++n) {
            auto iq = tx.modulate(sf);
            rx.feed(iq.data(),iq.size());
        }
        check(blocks > before && mux.services[0].stream == 0,"replacement SDC and audio");
        return mux.services[0].packet;
    };
    check(send({0x52,0x54,1,'b','z','s'}).signLanguage == "bzs","initial Libras label");
    for (auto app : {send({0x52,0x54,1,'b','Z','s'}), send({0x52,0x54,2,'b','z','s'}),
                     send({0x52,0x54,1}), send({0x52,0x54,1,'b','z','s',0}),
                     send({0x52,0x54})}) {
        check(app.stream == 1 && app.synchronous && app.domain == 0 &&
              app.application == 0x5254 && app.signLanguage.empty(),"keep video without a label");
    }
    check(send({0x52,0x54,1,'a','s','e'}).signLanguage == "ase","restore valid label");
    check(send({0x52}).stream == -1,"incomplete identifier");
    check(send({0x52,0x54,1,'b','z','s'},1).stream == -1,"foreign domain");
    check(send({0xff,0xff,1,'b','z','s'}).stream == -1,"legacy ID has no extension");
}

int main()
{
    videoMetadata();
    Status last;
    Multiplex received;
    int payloads = 0;
    Receiver rx([&](const Status& status, const Multiplex&) { last = status; },
                [&](int, const Bits&, const Multiplex& mux) { received = mux; ++payloads; }, true);

    // Check signed frequency and absolute power even without a valid FAC.
    for (int bin : {-54,54}) {
        rx.discontinuity();
        SymbolsIQ samples(3*Frame);
        for (size_t i = 0; i < samples.size(); ++i)
            samples[i] = std::polar(.5,Tau*bin*i/N);
        rx.feed(samples.data(),samples.size());
        check(last.frame < 0 && last.evaluation,"spectrum during acquisition");
        const auto& e = *last.evaluation;
        const auto peak = std::max_element(e.spectrum.begin(),e.spectrum.end());
        check(peak-e.spectrum.begin() == N/2+bin,"signed I/Q frequency");
        check(std::abs(*peak+6.0206) < .001,"tone amplitude");
        double power = 0;
        for (double db : e.psd) power += std::pow(10.,db/10)*SampleRate/N;
        check(std::abs(power-.25) < 1e-6,"integrated PSD");
    }

    enum Profile { AudioOnly, Libras, UnlabelledVideo };
    for (auto profile : {AudioOnly,Libras,UnlabelledVideo}) {
        const bool qam16 = profile != AudioOnly;
        rx.discontinuity();
        check(!last.evaluation,"clear on discontinuity");
        Programme p;
        p.qam16 = qam16;
        p.robustSDC = !qam16;
        if (qam16) p.videoBytes = 497;
        if (profile == Libras) p.signLanguage = "bzs";
        p.audioBytes = p.availableBytes();
        p.type9 = {0x23,0x80};
        Modulator tx(p);
        LogicalFrames frames;
        for (auto& frame : frames) frame.resize(8*(p.audioBytes+p.videoBytes));
        const int before = payloads;
        for (int i = 0; i < 4; ++i) {
            auto iq = tx.modulate(frames);
            rx.feed(iq.data(),iq.size());
        }
        check(last.frame > 0 && last.evaluation && payloads > before,"acquire multiplex");
        const auto& app = received.services[0].packet;
        check(received.services[0].stream == 0 && received.streams[0].low == p.audioBytes,
              "primary audio service");
        if (qam16) {
            check(app.stream == 1 && app.domain == 0 && app.application == 0x5254 &&
                  app.synchronous && app.length == 0 && received.streams[1].low == p.videoBytes,
                  "associated DRTV synchronous service");
            check(app.signLanguage == p.signLanguage,"DRTV sign language");
        } else {
            check(app.stream == -1,"audio-only service");
        }
        const auto saved = last.evaluation;
        check(saved->sdcOK && saved->haveMux && saved->robustSDC == p.robustSDC,"retain SDC");
        check(saved->fac.size() == 244 && saved->sdc.size() == 936 &&
              saved->msc.size() > 6400,"equalized constellations");
        check(saved->mer > 20 && saved->wmer > 20 && saved->snr > 15,"clean signal quality");
        check(saved->services == 4,"FAC service count");

        SymbolsIQ gap(3*Frame);
        rx.feed(gap.data(),gap.size());
        check(last.frame < 0 && last.evaluation && last.evaluation->msc.empty() &&
              last.evaluation->sdc.empty() && !last.evaluation->haveMux,"clear on loss of lock");
        check(saved->sdc.size() == 936,"published snapshot stays valid");
        for (int i = 0; i < 3; ++i) {
            auto iq = tx.modulate(frames);
            rx.feed(iq.data(),iq.size());
        }
        check(last.frame >= 0 && last.evaluation->sdcOK,"reacquire after silence");
    }
}
