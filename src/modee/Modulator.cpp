// SPDX-License-Identifier: GPL-2.0-or-later
#include "../DRMApplicationIds.h"
#include "Modulator.h"
#include <fftw3.h>
#include <stdexcept>

namespace modee {
void append(Bits& bits, unsigned value, int width)
{
    while (width > 0) bits.push_back((value >> --width) & 1);
}

namespace {
SymbolsIQ fac(const Programme& p, int f)
{
    // ES 201 980 §6.3. Single audio service, two identical descriptors.
    Bits bits;
    constexpr int identity[] = {0,1,1,2};
    append(bits,0,1);
    append(bits,identity[f],2);
    append(bits,1,1); // Mode E
    append(bits,0,4); // 100 kHz, 600 ms interleaver
    append(bits,p.qam16 ? 0 : 3,2);
    append(bits,p.robustSDC,1);
    append(bits,4,4);
    append(bits,0,3);
    append(bits,f%2,1);
    append(bits,0,1);
    for (int i = 0; i < 2; ++i) {
        append(bits,p.serviceId,24);
        append(bits,0,20); // short ID 0, unencrypted, unspecified language/genre
    }
    return encodeFAC(std::move(bits));
}

SymbolsIQ sdc(const Programme& p)
{
    if (p.serviceId < 1 || p.serviceId > 0xffffff || p.type9.size() < 2 ||
        p.type9.size() > 127 || p.audioBytes <= 0 || p.audioBytes > p.availableBytes())
        throw std::invalid_argument("Invalid DRM service ID or AAC parameters");
    auto chars = std::count_if(p.label.begin(),p.label.end(),[](unsigned char c) {
        return (c & 0xc0) != 0x80;
    });
    if (chars < 1 || chars > 16 || p.label.size() > 64 ||
        p.label.find_first_not_of(' ') == std::string::npos ||
        std::any_of(p.label.begin(),p.label.end(),[](unsigned char c) { return c < 32 || c == 127; }))
        throw std::invalid_argument("Use a service label of 1 to 16 characters");
    Bits bits;
    append(bits,0,4); // §6.4, one SDC block per cycle
    auto entity = [&](int type, size_t length, int initial) {
        append(bits,unsigned(length),7);
        append(bits,0,1);
        append(bits,type,4);
        append(bits,initial,4);
    };
    const bool video = p.videoBytes > 0;
    if (video && (p.slideshow || p.videoBytes<=16))
        throw std::invalid_argument("Invalid video stream");
    entity(0,p.slideshow || video ? 6 : 3,p.protection);
    append(bits,0,12);
    append(bits,p.audioBytes,12);
    if (p.slideshow || video) {
        append(bits,0,12);
        append(bits,video ? p.videoBytes : Programme::SlideBytes,12);
        const bool signedVideo = video && !p.signLanguage.empty();
        if (signedVideo && !drmapp::validLanguageCode(p.signLanguage))
            throw std::invalid_argument("Invalid sign language code");
        const int videoLength = signedVideo ? drmapp::SignedVideoLength : drmapp::VideoLength;
        entity(5,video ? videoLength : 4,1); // audio service 0, stream 1 (§6.4.3.6)
        if (video) {
            append(bits,0,8); // stream mode, reserved, no enhancement, DRM domain
        } else {
            append(bits,3,2); // packet mode, data units
            append(bits,0,2); // packet ID
            append(bits,1,4); // DAB application domain
            append(bits,Programme::SlideBytes-3,8);
        }
        append(bits,video ? drmapp::Video : 2,16); // DRTV lab marker or MOT slideshow
        if (signedVideo) {
            append(bits,drmapp::SignedVideoRole,8);
            for (unsigned char c : p.signLanguage) append(bits,c,8);
        }
    }
    entity(9,p.type9.size(),0);
    for (auto byte : p.type9) append(bits,byte,8);
    entity(1,p.label.size(),0);
    for (unsigned char c : p.label) append(bits,c,8);
    const size_t available = p.robustSDC ? 444 : 908;
    if (bits.size() > available) throw std::invalid_argument("Service label does not fit the SDC");
    bits.resize(available);
    return encodeSDC(std::move(bits),p.robustSDC);
}

// §8.4, tables 57 and 61. Gain reference amplitudes take precedence
// at overlapping AFS positions. All phases are in units of 2 pi / 1024.
using Row = std::array<IQ,Carriers>;
using PilotGrid = std::array<Row,Symbols>;
PilotGrid pilotGrid()
{
    constexpr int timePhase[] = {219,475,987,652,652,140,819,819,907,907,651,
                                 903,391,903,203,203,203,797,29,508,508};
    static_assert(std::size(timePhase) == std::size(timeCarriers));
    PilotGrid grid{};
    for (size_t i = 0; i < std::size(timePhase); ++i)
        grid[0][Edge+timeCarriers[i]] = std::polar(std::sqrt(2.),Tau*timePhase[i]/1024);
    const auto pilots = references();
    for (int s = 0; s < Symbols; ++s)
        for (auto& pilot : pilots[s]) grid[s][Edge+pilot.k] = 1./pilot.inverse;
    return grid;
}

IQ afs(int s, int k)
{
    constexpr int phase[2][54] = {
        {134,866,588,325,77,868,649,445,256,82,946,801,671,556,455,369,298,242,
         200,173,161,164,181,213,260,322,398,489,595,716,851,1001,142,322,516,725,
         949,164,417,685,968,242,554,881,199,556,927,289,690,82,512,957,393,868},
        {115,135,194,293,431,608,825,57,353,688,38,452,905,373,905,452,39,689,
         354,59,827,610,433,295,197,138,118,138,197,295,433,610,827,59,354,689,
         39,452,905,373,905,452,38,688,353,57,825,608,431,293,194,135,115,134}
    };
    return std::polar(1.,Tau*phase[s == 39][(k+Edge)/4]/1024);
}

// Smooth the OFDM boundaries inside the cyclic extension, then suppress
// sidelobes outside the nominal 100 kHz channel with a continuous FIR.
class OutputFilter {
    static constexpr int half = 128;
    std::array<double,half+1> taps{};
    std::array<IQ,2*half> previous{};
public:
    OutputFilter()
    {
        constexpr double cutoff = 48600./SampleRate;
        taps[0] = 2*cutoff;
        for (int i = 1; i <= half; ++i) {
            double a = Tau*i/(2*half);
            double window = 0.42+0.5*std::cos(a)+0.08*std::cos(2*a);
            taps[i] = window*std::sin(Tau*cutoff*i)/(Tau*i/2);
        }
    }

    SymbolsIQ apply(const SymbolsIQ& samples)
    {
        SymbolsIQ input(previous.begin(),previous.end());
        input.insert(input.end(),samples.begin(),samples.end());
        std::copy(input.end()-previous.size(),input.end(),previous.begin());
        SymbolsIQ out(samples.size());
        for (size_t i = 0; i < out.size(); ++i) {
            const IQ* x = &input[i+half];
            IQ y = taps[0]*x[0];
            for (int j = 1; j <= half; ++j) y += taps[j]*(x[-j]+x[j]);
            out[i] = y;
        }
        return out;
    }
};
}

struct Modulator::Impl {
    bool qam16 = false;
    int protection = 0;
    const PilotGrid grid = pilotGrid();
    SymbolsIQ description;
    std::array<SymbolsIQ,4> access;
    const std::vector<int> order = permutation(MuxCells,5);
    std::array<SymbolsIQ,6> history;
    int head = 0;
    fftw_complex buffer[N];
    fftw_plan plan;
    std::array<IQ,12> suffix{};
    OutputFilter filter;

    Impl()
    {
        plan = fftw_plan_dft_1d(N,buffer,buffer,FFTW_BACKWARD,FFTW_ESTIMATE);
        if (!plan) throw std::runtime_error("Mode E inverse FFT initialization failed");
    }
    ~Impl() { fftw_destroy_plan(plan); }

    SymbolsIQ interleave(const LogicalFrames& frames)
    {
        // §§7.6–7.7. Seed delayed branches with valid constellation points.
        SymbolsIQ msc;
        msc.reserve(4*MuxCells+2);
        for (auto& bits : frames) {
            history[head] = encodeMSC(bits,qam16,protection);
            if (history[1].empty())
                for (int i = 1; i < 6; ++i) history[i] = history[0];
            for (int i = 0; i < MuxCells; ++i)
                msc.push_back(history[(head+6-i%6)%6][order[i]]);
            head = (head+1)%6;
        }
        const double a = 1/std::sqrt(qam16 ? 10. : 2.);
        msc.emplace_back(a,a);
        msc.emplace_back(a,-a);
        return msc;
    }

    void transform(SymbolsIQ& out)
    {
        fftw_execute(plan);
        // FFTW's backward transform is unnormalised. Leave OFDM peak headroom.
        constexpr double scale = 0.012;
        auto sample = [&](int i) { return IQ(buffer[i][0],buffer[i][1])*scale; };
        for (int i = 0; i < Symbol; ++i) {
            auto v = sample((N+i-Guard)%N);
            if (i < int(suffix.size())) {
                double w = .5-.5*std::cos(Tau*(i+.5)/(2*suffix.size()));
                v = w*v+(1-w)*suffix[i];
                suffix[i] = sample(i);
            }
            out.push_back(v);
        }
    }

    SymbolsIQ run(const LogicalFrames& frames)
    {
        const auto msc = interleave(frames);
        SymbolsIQ samples;
        samples.reserve(4*Frame);
        size_t m = 0, d = 0;
        for (int f = 0; f < 4; ++f) {
            size_t a = 0;
            for (int s = 0; s < Symbols; ++s) {
                for (auto& bin : buffer) bin[0] = bin[1] = 0;
                for (int k = -Edge; k <= Edge; ++k) {
                    IQ v = grid[s][k+Edge];
                    if (v == IQ{}) {
                        if (reference(f,s,k)) v = afs(s,k);
                        else if (facCell(s,k)) v = access[f].at(a++);
                        else if (!f && s < 5) v = description.at(d++);
                        else v = msc.at(m++);
                    }
                    buffer[(k+N)%N][0] = v.real();
                    buffer[(k+N)%N][1] = v.imag();
                }
                transform(samples);
            }
            if (a != access[f].size()) throw std::logic_error("FAC map mismatch");
        }
        if (d != description.size() || m != msc.size())
            throw std::logic_error("SDC/MSC map mismatch");
        return filter.apply(samples);
    }
};

Modulator::Modulator() : impl(new Impl) {}
Modulator::Modulator(const Programme& p) : Modulator()
{
    impl->qam16 = p.qam16;
    impl->protection = p.protection;
    impl->description = sdc(p);
    for (int f = 0; f < 4; ++f) impl->access[f] = fac(p,f);
}

SymbolsIQ Modulator::modulate(const MdiSuperframe& sf)
{
    impl->qam16 = sf.qam16;
    impl->protection = sf.protection;
    impl->description = encodeSDC(sf.sdc,sf.robustSDC);
    for (int f = 0; f < 4; ++f) impl->access[f] = encodeFAC(sf.fac[f]);
    return impl->run(sf.msc);
}
Modulator::~Modulator() = default;
SymbolsIQ Modulator::modulate(const LogicalFrames& frames) { return impl->run(frames); }
}
