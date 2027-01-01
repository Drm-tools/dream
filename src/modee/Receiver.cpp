#include "Receiver.h"
#include "../DRMApplicationIds.h"
#include "Evaluation.h"
#include <fftw3.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <utility>

namespace modee {
namespace {
constexpr int Margin = 16, Early = 4;
using Spectrum = std::array<IQ,N>;
using Grid = std::array<Cell,Carriers>;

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
        } else if (type == 5 && !bits[p+7]) {
            // ES 201 980 §6.4.3.6. Keep the application domain with the identifier.
            // The enhancement bit precedes the three-bit application domain.
            auto& packet = next.services[id].packet;
            packet = {};
            if (length == 3 && field(bits,body+4,8) == 0) {
                packet = {field(bits,body+2,2),0,0,field(bits,body+12,16),0,true};
            } else if (length == drmapp::SignedVideoLength && field(bits,body+4,8) == 0) {
                const int app = field(bits,body+12,16);
                const int role = field(bits,body+28,8);
                std::string code;
                for (int i = 0; i < 3; ++i) code += char(field(bits,body+36+8*i,8));
                if (drmapp::validSignedVideo(app,role,code))
                    packet = {field(bits,body+2,2),0,0,app,0,true,code};
            } else if (length >= 4 && bits[body+4] && bits[body+5]) {
                const int domain = field(bits,body+9,3);
                const int bytes = field(bits,body+12,8);
                // DAB uses five reserved bits and an 11-bit user application.
                // Only expose DRM descriptors with a two-byte application field.
                if (bytes && (domain == 1 || (domain == 0 && length == 4))) {
                    const int app = domain ? field(bits,body+25,11) : field(bits,body+20,16);
                    packet = {field(bits,body+2,2),field(bits,body+6,2),bytes,app,domain};
                }
            }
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

    const bool evaluate;
    const bool trace = std::getenv("DREAM_MODEE_TRACE") != nullptr;
    unsigned traceFrames = 0;
    std::array<double,N> window{};
    std::vector<std::complex<float>> lastSDC;
    bool sdcOK = false, haveMux = false;

    Impl(Report r, Payload p, bool enabled) :
        report(std::move(r)), payload(std::move(p)), evaluate(enabled)
    {
        if (evaluate)
            for (int i = 0; i < N; ++i) window[i] = 0.5-0.5*std::cos(Tau*i/N);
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
        lastSDC.clear();
        sdcOK = haveMux = false;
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
            // A shifted FFT window produces a linear phase ramp. Remove
            // it before interpolation and edge extrapolation. Otherwise a
            // few samples of bias rotate the outer 16-QAM points.
            IQ slope{};
            for (size_t j = 1; j < row.size(); ++j)
                slope += h[j]*std::conj(h[j-1]);
            const double step = std::arg(slope)/16.;
            const IQ correction = std::polar(1.,-step);
            IQ phase = std::polar(1.,step*Edge);
            for (auto& sample : y) {
                sample *= phase;
                phase *= correction;
            }
            for (size_t j = 0; j < row.size(); ++j)
                h[j] = y[row[j].k+Edge]*row[j].inverse;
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
                    // ES 201 980 §6.2.3. Unallocated MSC capacity after part B is fill.
                    if (int(bits.size())/8 >= high+low) {
                        bits.resize(8*(high+low));
                        payload((chunks-5)%4,bits,mux);
                    }
                }
            }
            ++chunks;
        }
        if (f == 3) pending.clear();
    }

    // Measure the uncorrected complex input, including during acquisition.
    // Reuse the demodulator FFT. The instantaneous trace is in dBFS per bin,
    // the averaged periodogram in dBFS/Hz (periodic Hann, sum(w²) = 3N/8).
    void inputSpectrum(Evaluation& e)
    {
        for (int s = 0; s < Symbols; ++s) {
            for (int i = 0; i < N; ++i) {
                const IQ x = input[s*Symbol+i]*window[i];
                buffer[i][0] = x.real();
                buffer[i][1] = x.imag();
            }
            fftw_execute(plan);
            for (int i = 0; i < N; ++i) {
                const auto& b = buffer[(i+N/2)%N];
                const double power = b[0]*b[0]+b[1]*b[1];
                e.psd[i] += power;
                if (!s) e.spectrum[i] = 10*std::log10(std::max(1e-15,power/(N*N/4.)));
            }
        }
        for (auto& p : e.psd)
            p = 10*std::log10(std::max(1e-15,p/(Symbols*SampleRate*(3.*N/8))));
    }

    double prefixSNR(int t, double radians) const
    {
        // Compare the middle of the cyclic prefix with its repetition after
        // correcting the carrier offset. Both samples contribute noise.
        const IQ rotation = std::polar(1.,-radians*N);
        double total = 0, noise = 0;
        for (int s = 0; s < Symbols; ++s) {
            for (int i = Guard/4; i < 3*Guard/4; ++i) {
                const int j = t+s*Symbol+i;
                const IQ x = input[j], y = input[j+N]*rotation;
                total += std::norm(x)+std::norm(y);
                noise += std::norm(x-y);
            }
        }
        return total > noise ? 10*std::log10((total-noise)/std::max(noise,total*1e-12)) : NAN;
    }

    int process()
    {
        double radians;
        int t = timing(radians);
        Status status;
        double peak = 1e-10;
        for (int i = 0; i < Frame; ++i) peak = std::max(peak,std::norm(input[i]));
        status.levelDb = 10*std::log10(peak);
        auto diagnostic = [&](const char* reason) {
            const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now().time_since_epoch()).count();
            std::fprintf(stderr, "Mode E RX %lld %s expected=%d timing=%d peak=%.1f snr=%.1f offset=%.1f\n",
                static_cast<long long>(ms),reason,expected,t,status.levelDb,
                t < 0 ? NAN : prefixSNR(t,radians),t < 0 ? NAN : status.offsetHz);
        };
        std::shared_ptr<Evaluation> metrics;
        if (evaluate) {
            metrics = std::make_shared<Evaluation>();
            inputSpectrum(*metrics);
            status.evaluation = metrics;
        }
        if (t < 0) {
            if (trace && expected >= 0) diagnostic("prefix-loss");
            reset();
            report(status,mux);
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
        status.inverted = sense < 0;
        status.offsetHz = SampleRate*(radians/Tau+double(bin)/N);
        if (bits.empty() || field(bits,3,5) != 16 || (field(bits,8,2) != 0 && field(bits,8,2) != 3)) {
            if (trace && expected >= 0) diagnostic("FAC-loss");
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
            if (trace) diagnostic("discontinuity");
            reset();
            tracking = true;
        }
        reconfiguration = countdown;
        if (trace && traceFrames++ % 100 == 0) diagnostic("locked");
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
        if (metrics) {
            metrics->snr = prefixSNR(t,radians);
            metrics->services = field(bits,11,4);
            metrics->robustSDC = bits[10];
            metrics->measure(grid,f,qam16);
            // SDC occurs only once per superframe. Retain the latest block
            // between reports, but never across loss of lock or retuning.
            if (f == 0) {
                lastSDC = metrics->sdc;
                sdcOK = status.sdc;
                haveMux |= sdcOK;
            } else metrics->sdc = lastSDC;
            metrics->sdcOK = sdcOK;
            metrics->haveMux = haveMux;
        }
        report(status,mux);
        return Frame+t-Margin;
    }
};

Receiver::Receiver(Report r, Payload p, bool evaluate) : impl(new Impl(std::move(r),std::move(p),evaluate)) {}
Receiver::~Receiver() = default;

void Receiver::discontinuity()
{
    impl->input.clear();
    impl->reset();
    impl->report({},impl->mux);
}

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
