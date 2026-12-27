#include "Receiver.h"
#include <fftw3.h>
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace modee {
namespace {
// ETSI ES 201 980 V4.3.1, clause 8. At 192 kHz a symbol is 432+48
// samples. Mode E uses all 213 carriers, including k=0.
constexpr int N = 432, Guard = 48, Symbol = N+Guard, Symbols = 40;
constexpr int Frame = Symbols*Symbol, Edge = 106, Carriers = 2*Edge+1;
constexpr int Margin = 16, Early = 4;
constexpr double Tau = 6.283185307179586;
using Spectrum = std::array<IQ,N>;
using Grid = std::array<Cell,Carriers>;

struct Pilot {
    int k;
    IQ inverse;
};
using Pilots = std::array<std::vector<Pilot>,Symbols>;

Pilots references()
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

bool reference(int f, int s, int k)
{
    // Tables 57, 58 and 61. AFS only occupies two symbols per superframe.
    constexpr int time[] = {-80,-79,-77,-53,-52,-51,-32,-31,12,13,14,21,22,23,40,41,42,67,68,79,80};
    if (s == 0 && std::binary_search(std::begin(time),std::end(time),k)) return true;
    if (((f == 0 && s == 4) || (f == 3 && s == 39)) && (k-2)%4 == 0) return true;
    return (k-2-4*(s%4))%16 == 0;
}

bool facCell(int s, int k)
{
    constexpr int first[] = {-82,-78,-90,-86}; // Table 66
    return s >= 5 && s <= 26 && k >= first[s%4] && k <= (s == 26 ? -58 : 90)
           && (k-first[s%4])%16 == 0;
}

int field(const Bits& bits, int start, int count)
{
    int value = 0;
    while (count--) value = 2*value+bits[start++];
    return value;
}

// 6.4. Apply only complete, current SDC entities. Descriptions can span
// multiple SDC blocks, so a label need not accompany the audio parameters.
bool parseSDC(const Bits& bits, Multiplex& mux)
{
    Multiplex next = mux;
    int end = int(bits.size());
    for (int p = 4; p+12 <= end; ) {
        const int length = field(bits,p,7), type = field(bits,p+8,4);
        const int body = p+12, limit = body+4+8*length;
        if (!length) break;
        if (limit > end) return false;
        int id = field(bits,body,2);
        if (type == 0 && !bits[p+7]) {
            if (length%3 || length > 12) return false;
            next.protectionA = id;
            next.protectionB = field(bits,body+2,2);
            next.streams = {};
            for (int i = 0; i < length/3; ++i) {
                int pos = body+4+24*i;
                next.streams[i] = {field(bits,pos,12),field(bits,pos+12,12)};
            }
        } else if (type == 1 && length <= 64) {
            auto& label = next.services[id].label;
            label.clear();
            for (int i = body+4; i < limit; i += 8) label += char(field(bits,i,8));
        } else if (type == 9 && length >= 2 && !bits[p+7]) {
            auto& service = next.services[id];
            service.stream = field(bits,body+2,2);
            service.audioParams.assign(bits.begin()+body+4,bits.begin()+limit);
        }
        p = limit;
    }
    mux = std::move(next);
    return true;
}
}

struct Receiver::Impl {
    Report report;
    Payload payload;
    const Pilots pilots = references();
    const std::vector<int> order = permutation(MuxCells,5);
    std::vector<Spectrum> spectra{Symbols};
    std::vector<Grid> grid{Symbols};
    std::vector<IQ> input;
    fftw_complex buffer[N];
    fftw_plan plan;
    int bin = 0, sense = 1, expected = -1;
    bool tracking = false;
    Multiplex mux;
    Cells pending;
    std::array<Cells,6> history;
    int chunks = 0;
    int reconfiguration = 0;

    Impl(Report r, Payload p) : report(std::move(r)), payload(std::move(p))
    {
        plan = fftw_plan_dft_1d(N,buffer,buffer,FFTW_FORWARD,FFTW_ESTIMATE);
        if (!plan) throw std::runtime_error("Mode E FFT initialization failed");
    }
    ~Impl() { fftw_destroy_plan(plan); }

    void reset()
    {
        tracking = false;
        expected = -1;
        chunks = 0;
        pending.clear();
        reconfiguration = 0;
        mux = {};
    }

    // Fold cyclic prefix correlations over a frame. During tracking, leave
    // headroom on either side of the nominal boundary for sample clock drift.
    int timing(double& radians)
    {
        std::array<IQ,Symbol> corr{};
        double energy = 0;
        for (int i = 0; i < Frame; ++i) {
            corr[i%Symbol] += std::conj(input[i])*input[i+N];
            energy += std::norm(input[i]);
        }
        IQ best{}, sum{};
        int offset = 0;
        for (int i = 0; i < Guard; ++i) sum += corr[i];
        for (int t = 0; t < Symbol; ++t) {
            if ((!tracking || std::abs(t-Margin) <= 8) && std::norm(sum) > std::norm(best)) {
                best = sum;
                offset = t;
            }
            sum += corr[(t+Guard)%Symbol]-corr[t];
        }
        radians = std::arg(best)/N;
        return std::abs(best) > 0.015*energy ? offset : -1;
    }

    void transform(int t, double radians)
    {
        Spectrum window;
        for (int i = 0; i < N; ++i) window[i] = std::polar(1.,-i*radians);
        for (auto& spectrum : spectra) {
            for (int i = 0; i < N; ++i) {
                IQ x = input[t+Guard-Early+i]*window[i];
                buffer[i][0] = x.real();
                buffer[i][1] = x.imag();
            }
            fftw_execute(plan);
            for (int i = 0; i < N; ++i) spectrum[i] = {buffer[i][0],buffer[i][1]};
            t += Symbol;
        }
    }

    // Differential gain-pilot correlation cancels the phase of each
    // symbol. Search frame alignment, whole-carrier offset and IQ sense.
    int acquire()
    {
        double best = 0;
        int start = 0;
        for (int d : {1,-1}) for (int b = -32; b <= 32; ++b) {
            std::array<IQ,Symbols> score{};
            for (int s = 0; s < Symbols; ++s) {
                const auto& row = pilots[s];
                for (int i = 0; i < Symbols; ++i) {
                    const Spectrum& y = spectra[i];
                    IQ prev{}, sum{};
                    for (auto& pilot : row) {
                        IQ v = y[(N+b+d*pilot.k)%N];
                        IQ h = (d == 1 ? v : std::conj(v))*pilot.inverse;
                        sum += h*std::conj(prev);
                        prev = h;
                    }
                    score[(Symbols+i-s)%Symbols] += sum;
                }
            }
            for (int i = 0; i < Symbols; ++i) {
                if (std::norm(score[i]) <= best) continue;
                best = std::norm(score[i]);
                start = i;
                bin = b;
                sense = d;
            }
        }
        return start;
    }

    void equalize()
    {
        for (int s = 0; s < Symbols; ++s) {
            std::array<IQ,Carriers> y;
            for (int k = -Edge; k <= Edge; ++k) {
                IQ v = spectra[s][(N+bin+sense*k)%N];
                y[k+Edge] = (sense == 1 ? v : std::conj(v))*std::polar(1.,Tau*k*Early/N);
            }
            const auto& row = pilots[s];
            std::array<IQ,16> h;
            double power = 0;
            for (size_t j = 0; j < row.size(); ++j) {
                h[j] = y[row[j].k+Edge]*row[j].inverse;
                power += std::norm(h[j]);
            }
            power /= row.size();
            size_t j = 0;
            for (int k = -Edge; k <= Edge; ++k) {
                if (j+1 < row.size() && k >= row[j+1].k) ++j;
                IQ gain = h[j];
                if (j+1 < row.size() && k > row[j].k)
                    gain += (h[j+1]-gain)*((k-row[j].k)/16.);
                const double w = std::norm(gain);
                Cell& c = grid[s][k+Edge];
                c = {};
                if (w > 1e-6*power) {
                    c.value = std::complex<float>(y[k+Edge]/gain);
                    c.weight = float(w/power);
                }
            }
        }
    }

    void multiplex(int f)
    {
        // 7.6 and 7.7. MSC cells cross transmission frame boundaries.
        // Two dummy cells terminate each group of four multiplex frames.
        while (pending.size() >= MuxCells) {
            history[chunks%6].assign(pending.begin(),pending.begin()+MuxCells);
            pending.erase(pending.begin(),pending.begin()+MuxCells);
            if (chunks >= 5) {
                Cells original(MuxCells);
                for (int i = 0; i < MuxCells; ++i)
                    original[order[i]] = history[(chunks-5+i%6)%6][i];
                int high = 0, low = 0;
                for (auto stream : mux.streams) {
                    high += stream.high;
                    low += stream.low;
                }
                if (high+low) {
                    Bits bits = decodeMSC(original,mux.qam16,mux.protectionA,mux.protectionB,high);
                    if (int(bits.size())/8 == high+low) payload((chunks-5)%4,bits,mux);
                }
            }
            ++chunks;
        }
        if (f == 3) pending.clear();
    }

    int process()
    {
        double radians;
        int t = timing(radians);
        if (t < 0) {
            reset();
            report({},mux);
            return Frame;
        }
        transform(t,radians);
        if (!tracking) {
            int start = acquire();
            tracking = true;
            if (start) return t+start*Symbol-Margin;
        }
        equalize();
        Cells fac;
        for (int s = 5; s <= 26; ++s)
            for (int k = -Edge; k <= Edge; ++k)
                if (facCell(s,k)) fac.push_back(grid[s][k+Edge]);
        Bits bits = decodeFAC(fac);
        Status status;
        status.inverted = sense < 0;
        status.offsetHz = SampleRate*(radians/Tau+double(bin)/N);
        if (bits.empty() || field(bits,3,5) != 16 || (field(bits,8,2) != 0 && field(bits,8,2) != 3)) {
            reset();
            report(status,mux);
            return Frame+t-Margin;
        }
        const int id = field(bits,1,2);
        int f = status.frame = id == 1 ? 2-bits[18] : id == 2 ? 3 : 0;
        bool qam16 = !bits[8];
        // Never combine interleaver history across a configuration change.
        const int countdown = field(bits,15,3);
        if ((expected >= 0 && (expected != f || qam16 != mux.qam16)) ||
            (f == 0 && reconfiguration == 1 && countdown != 1)) {
            reset();
            tracking = true;
        }
        reconfiguration = countdown;
        mux.qam16 = qam16;
        for (int p : {20,64}) {
            auto& service = mux.services[field(bits,p+24,2)];
            int serviceID = field(bits,p,24);
            if (service.id >= 0 && service.id != serviceID) service = {};
            service.id = serviceID;
        }
        if (f == 0 || expected >= 0) {
            expected = (f+1)%4;
            Cells sdc;
            for (int s = 0; s < Symbols; ++s) {
                for (int k = -Edge; k <= Edge; ++k) {
                    if (reference(f,s,k) || facCell(s,k)) continue;
                    (f == 0 && s < 5 ? sdc : pending).push_back(grid[s][k+Edge]);
                }
            }
            if (f == 0) {
                Bits data = decodeSDC(sdc,bits[10]);
                status.sdc = !data.empty() && parseSDC(data,mux);
            }
            multiplex(f);
        }
        report(status,mux);
        return Frame+t-Margin;
    }
};

Receiver::Receiver(Report r, Payload p) : impl(new Impl(std::move(r),std::move(p))) {}
Receiver::~Receiver() = default;

void Receiver::feed(const IQ* samples, size_t count)
{
    if (!count) return;
    auto& input = impl->input;
    input.insert(input.end(),samples,samples+count);
    while (input.size() >= Frame+Symbol) {
        int consumed = impl->process();
        input.erase(input.begin(),input.begin()+consumed);
    }
}
}
