#include "Session.h"
#include "../DataIO.h"
#include "../TextMessage.h"
#include "../datadecoding/DataDecoder.h"
#include "../MSC/aacsuperframe.h"
#include "../MSC/xheaacsuperframe.h"
#include "../sourcedecoders/AudioCodec.h"
#include "../sound/soundfactory.h"
#include "../util/AudioFile.h"
#include "../util/Settings.h"
#ifdef USE_SOAPYSDR
#include "../sound/drm_soapySDR.h"
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#endif
#ifdef HAVE_LIBSNDFILE
#include <sndfile.h>
#endif
#include <algorithm>
#include <fstream>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#ifndef _WIN32
#include <cerrno>
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>
#endif

namespace modee {
CDataParam dataParams(const Packet& packet)
{
    CDataParam data;
    data.eAppDomain = packet.domain ? CDataParam::AD_DAB_SPEC_APP : CDataParam::AD_DRM_SPEC_APP;
    data.iUserAppIdent = packet.application;
    data.signLanguage = packet.signLanguage;
    data.iPacketLen = packet.length;
    data.iPacketID = packet.id;
    if (packet.synchronous) data.ePacketModInd = CDataParam::PM_SYNCHRON_STR_MODE;
    return data;
}


Options::Options(const CSettings& s)
    : file(s.Get("command","fileio")), radio(s.Get("Receiver","snddevin")),
      output(s.Get("Receiver","snddevout")), wav(s.Get("command","writewav")),
      frequencyKHz(s.Get("Receiver","frequency",0)), service(s.Get("command","mode-e-service",-1))
{}

namespace {
// Part A of every stream precedes part B of every stream in an MSC frame.
struct Positions {
    int a = 0, b = 0;
    Positions(const Multiplex& mux, int stream) {
        for (int i = 0; i < 4; ++i) {
            b += mux.streams[i].high;
            if (i < stream) {
                a += mux.streams[i].high;
                b += mux.streams[i].low;
            }
        }
    }
};

struct ParameterLock {
    CParameter& params;
    explicit ParameterLock(CParameter& p) : params(p) { params.Lock(); }
    ~ParameterLock() { params.Unlock(); }
};

class Applications {
    Progress& progress;
    const Options& options;
    CSingleBuffer<_BINARY> buffer;
    int bits = 0;

public:
    Applications(Progress& p, const Options& o) : progress(p), options(o) {}

    // Called on the RX worker, shared with the narrowband decoder. Keep the
    // service table and selection used by the existing viewers in sync.
    void update(const Multiplex& mux)
    {
        if (!options.decoder || !options.parameters) return;
        auto& params = *options.parameters;
        ParameterLock lock(params);
        unsigned mask = 0;
        int first = -1;
        bool changed = false;
        for (int i = 0; i < 4; ++i) {
            const auto& src = mux.services[i];
            auto& dst = params.Service[i];
            const auto& packet = src.packet;
            CDataParam data;
            if (packet.stream >= 0 && packet.stream < 4 && packet.stream != src.stream) {
                data = dataParams(packet);
                const auto app = CDataDecoder::GetAppType(data);
                const bool supported = packet.domain == 0 ? app != CDataDecoder::AT_NOT_SUP :
                    (app == CDataDecoder::AT_MOTSLIDESHOW || app == CDataDecoder::AT_JOURNALINE ||
                     app == CDataDecoder::AT_BROADCASTWEBSITE || app == CDataDecoder::AT_EPG);
                const auto& stream = mux.streams[packet.stream];
                const int size = stream.high + stream.low;
                const bool valid = packet.synchronous ? (app == CDataDecoder::AT_VIDEO && size > 16) :
                    (packet.length > 0 && size % (packet.length+3) == 0);
                if (supported && size && valid) {
                    data.iStreamID = packet.stream;
                    mask |= 1U << i;
                    if (first < 0) first = i;
                }
            }
            const auto id = src.id < 0 ? uint32_t(SERV_ID_NOT_USED) : uint32_t(src.id);
            if (dst.DataParam.transportDiffersFrom(data) || dst.iServiceID != id) {
                changed = true;
                params.DataComponentStatus[i].SetStatus(NOT_PRESENT);
            }
            dst.iServiceID = id;
            dst.strLabel = src.label;
            dst.eAudDataFlag = src.stream >= 0 ? CService::SF_AUDIO : CService::SF_DATA;
            dst.DataParam = data;
            dst.AudioParam.iStreamID = src.stream >= 0 ? src.stream : STREAM_ID_NOT_USED;
            params.Stream[i].iLenPartA = mux.streams[i].high;
            params.Stream[i].iLenPartB = mux.streams[i].low;
        }
        progress.dataMask = mask;
        if (progress.selected >= 0) params.SetCurSelAudioService(progress.selected);
        if (first >= 0 && !(mask & (1U << params.GetCurSelDataService())))
            params.SetCurSelDataService(first);
        const int selected = first < 0 ? -1 : params.GetCurSelDataService();
        if (changed || selected != progress.dataService) options.decoder->SetInitFlag();
        progress.dataService = selected;
    }

    void receive(const Bits& payload, const Multiplex& mux)
    {
        update(mux);
        if (progress.dataService < 0) return;
        auto& params = *options.parameters;
        ParameterLock lock(params);
        const int selected = params.GetCurSelDataService();
        const int index = mux.services[selected].packet.stream;
        if (!(progress.dataMask & (1U << selected))) return;
        const auto& stream = mux.streams[index];
        const Positions pos(mux,index);
        const int n = 8*(stream.high+stream.low);
        if (8*(pos.b+stream.low) > int(payload.size())) return;
        if (bits != n) {
            bits = n;
            buffer.Init(bits);
            options.decoder->SetInitFlag();
        }
        params.SetNumDataDecoderBits(bits);
        auto out = buffer.QueryWriteBuffer()->begin();
        out = std::copy_n(payload.begin()+8*pos.a,8*stream.high,out);
        std::copy_n(payload.begin()+8*pos.b,8*stream.low,out);
        buffer.Put(bits);
        options.decoder->WriteFrame(params, buffer, RM_ROBUSTNESS_MODE_E);
    }
};

class Audio {
    Progress& progress;
    const Options& options;
    std::unique_ptr<CSoundFactoryOut> outputs;
    CWriteData localPlayback;
    CWriteData* playback = nullptr;
    CWaveFile wave;
    CAudioCodec* codec = nullptr;
    std::unique_ptr<AudioSuperFrame> parser;
    Bits config, high, low;
    int rate = 0, playbackRate = 0, bufferSize = 0, waveRate = 0, partA = 0, partB = 0;
    int selected = -1, serviceId = -1;
    CAudioParam params;
    CTextMessageDecoder text{false};
    CVector<_BINARY> textBits{SIZEOF__BYTE * NUM_BYTES_TEXT_MESS_IN_AUD_STR};

    void play(const CVector<_REAL>& l, const CVector<_REAL>& r)
    {
        if (l.Size() <= 0 || l.Size() != r.Size()) return;
        CVector<short> pcm(2*l.Size());
        for (int i = 0; i < l.Size(); ++i) {
            pcm[2*i] = short(std::clamp(double(l[i]),-32768.,32767.));
            pcm[2*i+1] = short(std::clamp(double(r[i]),-32768.,32767.));
        }
        if (!options.wav.empty()) {
            if (!waveRate) {
                wave.Open(options.wav,rate);
                if (!wave.IsOpen()) throw std::runtime_error("Cannot open WAV output");
                waveRate = rate;
            }
            if (rate != waveRate) throw std::runtime_error("Sample rate changed during WAV recording");
            for (int i = 0; i < pcm.Size(); i += 2) wave.AddStereoSample(pcm[i],pcm[i+1]);
        } else if (options.output != "null") {
            if (!playback) playback = options.playback;
            if (!playback) {
                outputs = std::make_unique<CSoundFactoryOut>();
                std::string name = options.output;
                if (name.empty()) {
                    std::vector<std::string> names, descriptions;
                    outputs->Enumerate(names,descriptions,name);
                }
                outputs->SetItem(name);
                localPlayback.SetSoundInterface(outputs->GetItem());
                playback = &localPlayback;
            }
            if (bufferSize != pcm.Size() || playbackRate != rate) {
                bufferSize = pcm.Size();
                playback->OpenPlayback(rate,bufferSize);
                playbackRate = rate;
            }
            playback->WriteAudio(pcm,pcm.Size());
        }
        if (options.evaluate && options.playback)
            options.playback->AddAudioForSpectrum(pcm,rate,progress.rate == 0);
        progress.rate = rate;
        ++progress.audio;
    }

    bool configure(const Service& service, Stream stream)
    {
        CVector<_BINARY> bits(int(service.audioParams.size()));
        std::copy(service.audioParams.begin(),service.audioParams.end(),bits.begin());
        bits.ResetBitAccess();
        if (params.setFromType9Bits(bits,unsigned(bits.Size()/8))) return false;
        partA = stream.high;
        partB = stream.low - (params.bTextflag ? NUM_BYTES_TEXT_MESS_IN_AUD_STR : 0);
        const int size = 2*(partA+partB);
        if (partB < 0 || size < 4) return false;
        if (params.eAudioCoding == CAudioParam::AC_AAC) {
            if (params.eAudioSamplRate != CAudioParam::AS_24KHZ &&
                params.eAudioSamplRate != CAudioParam::AS_48KHZ) return false;
            auto p = std::make_unique<AACSuperFrame>();
            p->init(params,RM_ROBUSTNESS_MODE_E,2*partA,2*partB);
            parser = std::move(p);
        } else if (params.eAudioCoding == CAudioParam::AC_xHE_AAC) {
            auto p = std::make_unique<XHEAACSuperFrame>();
            p->init(params,unsigned(size));
            parser = std::move(p);
        } else return false;
        codec = CAudioCodec::GetDecoder(params.eAudioCoding,true);
        if (!codec) {
            // A missing audio codec must not stop an independent data service.
            if (progress.dataMask) return false;
            throw std::runtime_error("Audio decoder unavailable in this build");
        }
        codec->Init(params,size*8);
        if (!codec->DecOpen(params,rate) || rate <= 0) {
            reset();
            return false;
        }
        progress.audioParams = params;
        if (params.bTextflag) text.Init(&progress.audioParams.strTextMessage);
        config = service.audioParams;
        serviceId = service.id;
        return true;
    }

public:
    Audio(Progress& p, const Options& o) : progress(p), options(o) { CAudioCodec::InitCodecList(); }
    ~Audio()
    {
        reset();
        if (playback) playback->Stop();
        CAudioCodec::UnrefCodecList();
    }
    void reset()
    {
        high.clear();
        low.clear();
        config.clear();
        parser.reset();
        if (codec) codec->DecClose();
        codec = nullptr;
        selected = progress.selected = -1;
        progress.audioParams = CAudioParam();
        if (options.evaluate) progress.rate = 0;
        progress.audioOK = false;
    }

    void receive(int frame, const Bits& data, const Multiplex& mux, int choice)
    {
        ++progress.msc;
        if (choice < 0)
            for (int i = 0; i < 4; ++i)
                if (mux.services[i].stream >= 0) { choice = i; break; }
        if (choice < 0 || choice >= 4) { reset(); return; }
        const auto& svc = mux.services[choice];
        if (svc.stream < 0 || svc.audioParams.empty()) { reset(); return; }
        const auto stream = mux.streams[svc.stream];
        if (choice != selected || config != svc.audioParams || svc.id != serviceId ||
            partA != stream.high || partB != stream.low-(params.bTextflag ? NUM_BYTES_TEXT_MESS_IN_AUD_STR : 0)) {
            reset();
            if ((frame&1) || !configure(svc,stream)) return;
            selected = progress.selected = choice;
        }

        // Each 100 ms logical frame has its own text field. Feed it to
        // the shared decoder before combining the two audio halves.
        if (!(frame&1)) { high.clear(); low.clear(); }
        else if (high.empty() && low.empty()) return;
        const Positions pos(mux,svc.stream);
        const int a = pos.a, b = pos.b;
        if (params.bTextflag) {
            std::copy_n(data.begin()+8*(b+partB),textBits.Size(),textBits.begin());
            text.Decode(textBits);
        }
        high.insert(high.end(),data.begin()+8*a,data.begin()+8*(a+partA));
        low.insert(low.end(),data.begin()+8*b,data.begin()+8*(b+partB));
        if (!(frame&1)) return;
        CVectorEx<_BINARY> block;
        block.Init(int(high.size()+low.size()));
        std::copy(high.begin(),high.end(),block.begin());
        std::copy(low.begin(),low.end(),block.begin()+high.size());
        block.ResetBitAccess();
        high.clear();
        low.clear();
        progress.audioOK = false;
        if (!parser->parse(block)) { ++progress.errors; return; }
        const auto previousErrors = progress.errors;
#ifdef HAVE_DRTV_RX
        const auto previousAudio = progress.audio;
        unsigned decodedSamples = 0;
#endif
        for (unsigned i = 0; i < parser->getNumFrames(); ++i) {
            std::vector<uint8_t> bytes;
            uint8_t crc = 0;
            parser->getFrame(bytes,crc,i);
            // FAAD2 fills caller-provided buffers. FDK resizes them itself.
            const int samples = params.eSBRFlag == CAudioParam::SB_USED ? 1920 : 960;
            CVector<_REAL> left(samples), right(samples);
            const auto result = bytes.empty() ? CAudioCodec::DECODER_ERROR_CORRUPTED :
                                codec->Decode(bytes,crc,left,right);
            if (result == CAudioCodec::DECODER_ERROR_OK) {
                play(left,right);
#ifdef HAVE_DRTV_RX
                decodedSamples += unsigned(left.Size());
#endif
            }
            else if (result != CAudioCodec::DECODER_DELAY) ++progress.errors;
        }
        progress.audioOK = parser->getNumFrames() && progress.errors == previousErrors;
#ifdef HAVE_DRTV_RX
        // Both logical halves have now been delivered. USAC access units
        // may span superframes and need their own sample mapping.
        if (progress.audioOK &&
            progress.audio-previousAudio == parser->getNumFrames() &&
            playback && options.decoder && selected == progress.dataService) {
            if (const auto end = playback->PlaybackEnd()) {
                const auto delay = codec->DecoderDelaySamples();
                if (params.eAudioCoding == CAudioParam::AC_AAC)
                    options.decoder->AnchorAudio(uint32_t(svc.id),9000,*end,delay,unsigned(rate));
                else if (params.eAudioCoding == CAudioParam::AC_xHE_AAC) {
                    options.decoder->DecodedXhe(uint32_t(svc.id),decodedSamples,unsigned(rate));
                    options.decoder->AnchorXhe(uint32_t(svc.id),*end,delay);
                }
            }
        }
#endif
    }
};

constexpr int Block = 1920;
void replay(const std::string& path, Receiver& rx, Control& control)
{
    std::array<IQ,Block> iq;
    if (path.size() >= 6 && path.substr(path.size()-6) == ".iq192") {
        std::array<unsigned char,8*Block> raw;
        auto sample = [&](int i) {
            const auto* p = raw.data()+4*i;
            return (p[0]+256.*p[1]+65536.*p[2]+16777216.*(p[3] < 128 ? int(p[3]) : p[3]-256))/2147483648.;
        };
        auto feed = [&](int n) {
            for (int i = 0; i < n; ++i) iq[i] = {sample(2*i),sample(2*i+1)};
            rx.feed(iq.data(),n);
        };
#ifndef _WIN32
        if (std::filesystem::is_fifo(path)) {
            // Stop must work even before the writer connects or if it stalls.
            struct Pipe {
                int fd;
                ~Pipe() { if (fd >= 0) ::close(fd); }
            } pipe{::open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC)};
            if (pipe.fd < 0) throw std::runtime_error("Cannot open I/Q pipe");
            pollfd input{pipe.fd, POLLIN, 0};
            size_t used = 0;
            while (!control.stop) {
                const int ready = ::poll(&input,1,50);
                if (!ready || (ready < 0 && errno == EINTR)) continue;
                if (ready < 0) throw std::runtime_error("Cannot poll I/Q pipe");
                const auto n = ::read(pipe.fd,raw.data()+used,raw.size()-used);
                if (n < 0 && (errno == EINTR || errno == EAGAIN)) continue;
                if (n < 0) throw std::runtime_error("Cannot read I/Q pipe");
                if (!n) {
                    if (used) feed(int(used/8));
                    break;
                }
                used += size_t(n);
                if (used == raw.size()) {
                    feed(Block);
                    used = 0;
                }
            }
            return;
        }
#endif
        std::ifstream file(path,std::ios::binary);
        if (!file) throw std::runtime_error("Cannot open I/Q file");
        while (!control.stop && file) {
            file.read(reinterpret_cast<char*>(raw.data()),raw.size());
            feed(int(file.gcount()/8));
        }
        return;
    }
#ifdef HAVE_LIBSNDFILE
    SF_INFO info{};
    std::unique_ptr<SNDFILE,decltype(&sf_close)> file(sf_open(path.c_str(),SFM_READ,&info),sf_close);
    if (!file || info.samplerate != SampleRate || info.channels != 2)
        throw std::runtime_error("Expected stereo 192 kHz I/Q WAV or signed 32-bit .iq192");
    std::array<double,2*Block> raw;
    while (!control.stop) {
        auto n = sf_readf_double(file.get(),raw.data(),Block);
        if (!n) break;
        for (int i = 0; i < n; ++i) iq[i] = {raw[2*i],raw[2*i+1]};
        rx.feed(iq.data(),size_t(n));
    }
#else
    throw std::runtime_error("Use .iq192 or enable libsndfile for WAV input");
#endif
}

void live(const Options& options, Receiver& rx, Control& control)
{
#ifdef USE_SOAPYSDR
    if (options.frequencyKHz <= 0) throw std::runtime_error("Specify -r <frequency in kHz>");
    CSoapySDRIn radio(options.sdrControls);
    std::vector<std::string> names, descriptions;
    std::string defaultDevice;
    radio.Enumerate(names,descriptions,defaultDevice);
    if (std::find(names.begin(),names.end(),options.radio) == names.end()) {
        for (size_t i = 0; i < names.size(); ++i)
            std::cerr << names[i] << " " << descriptions[i] << std::endl;
        throw std::runtime_error("Select a SoapySDR receiver with -I or use -f <IQ file>");
    }
    radio.SetItem(options.radio);
    radio.SetFrequency(options.frequencyKHz,false);
    // Acquisition and FEC run in bursts. Keep draining the SDR while
    // decoding a frame, and discard stale samples if the consumer stalls.
    CParameter params;
    struct Packet {
        std::array<short,2*Block> samples;
        bool gap;
    };
    std::mutex mutex;
    std::condition_variable ready;
    std::deque<Packet> queue;
    std::exception_ptr failure;
    std::atomic<bool> done{false};
    CVector<short> raw(2*Block);
    radio.Init(SampleRate,2*Block,true);
    std::thread reader([&] {
        try {
            unsigned errors = 0;
            while (!done && !control.stop) {
                bool discontinuity = false;
                radio.ApplyControls([&](int khz) {
                    radio.SetFrequency(khz, false);
                    discontinuity = true;
                });
                if (radio.readBlock(raw, params, discontinuity)) {
                    if (++errors == 1) std::cerr << "Mode E: SDR stream interrupted" << std::endl;
                    if (errors >= 8) throw std::runtime_error("SoapySDR read failed at 192 kS/s");
                    continue;
                }
                std::lock_guard<std::mutex> lock(mutex);
                if (discontinuity) queue.clear();
                if (queue.size() >= SampleRate/Block) {
                    queue.clear();
                    errors = 1;
                    std::cerr << "Mode E: capture queue overrun" << std::endl;
                }
                queue.emplace_back();
                auto& packet = queue.back();
                std::copy_n(raw.begin(),2*Block,packet.samples.begin());
                packet.gap = discontinuity || errors != 0;
                errors = 0;
                ready.notify_one();
            }
        } catch (...) {
            std::lock_guard<std::mutex> lock(mutex);
            failure = std::current_exception();
        }
        {
            std::lock_guard<std::mutex> lock(mutex);
            done = true;
        }
        ready.notify_one();
    });
    try {
        std::array<IQ,Block> iq;
        while (!control.stop) {
            std::unique_lock<std::mutex> lock(mutex);
            ready.wait(lock,[&] { return done || !queue.empty(); });
            if (failure) std::rethrow_exception(failure);
            if (done) break;
            auto packet = queue.front();
            queue.pop_front();
            lock.unlock();
            if (packet.gap) rx.discontinuity();
            for (int i = 0; i < Block; ++i)
                iq[i] = {packet.samples[2*i]/32768.,packet.samples[2*i+1]/32768.};
            rx.feed(iq.data(),Block);
        }
    } catch (...) {
        done = true;
        reader.join();
        throw;
    }
    reader.join();
#else
    throw std::runtime_error("Use -f <IQ file> or enable SoapySDR reception");
#endif
}
}

int run(const Options& options, Control& control)
{
    try {
        if (!options.file.empty() && !options.wav.empty() && std::filesystem::exists(options.wav) &&
            std::filesystem::equivalent(options.file,options.wav))
            throw std::runtime_error("IQ input and WAV output must be different files");
        Progress p;
        Audio audio(p,options);
        Applications applications(p,options);
        Receiver rx([&](const Status& status, const Multiplex& mux) {
            p.status = status;
            p.mux = mux;
            if (status.frame >= 0) ++p.fac;
            else audio.reset();
            if (status.sdc) ++p.sdc;
            if (status.frame < 0 || status.sdc) applications.update(mux);
            if (control.update) control.update(p);
        },[&](int f, const Bits& bits, const Multiplex& mux) {
            applications.receive(bits,mux);
            audio.receive(f,bits,mux,control.service.load());
        },options.evaluate);
        if (options.file.empty()) live(options,rx,control);
        else replay(options.file,rx,control);
        std::cerr << "Mode E FAC=" << p.fac << " SDC=" << p.sdc << " MSC=" << p.msc
                  << " audio=" << p.audio << " errors=" << p.errors << " rate=" << p.rate << std::endl;
        return p.fac && (options.wav.empty() || p.audio) ? 0 : 1;
    } catch (const CGenErr& e) {
        std::cerr << "Mode E: " << e.strError << std::endl;
        throw std::runtime_error(e.strError);
    } catch (const std::exception& e) {
        std::cerr << "Mode E: " << e.what() << std::endl;
        throw;
    }
}

int console(const CSettings& settings)
{
    Options options(settings);
    CParameter parameters;
    CDataDecoder decoder;
    for (int i = 0; i < MAX_NUM_PACK_PER_STREAM; ++i)
        decoder.getApplication(i)->queueObjects();
    options.parameters = &parameters;
    options.decoder = &decoder;
    Control control;
    control.service = options.service;
    std::array<std::string,4> labels, signLanguages;
    control.update = [&](const Progress& p) {
        if (p.dataService >= 0) {
#ifdef HAVE_DRTV_RX
            const auto& service = p.mux.services[p.dataService];
            if (service.packet.synchronous) {
                const auto batch = decoder.TakeVideo(uint32_t(service.id));
                if (!batch.units.empty())
                    std::cerr << "DRTV synchronous video AUs=" << batch.units.size() << std::endl;
            }
#endif
            CMOTObject slide;
            if (decoder.GetMOTObject(slide,CDataDecoder::AT_MOTSLIDESHOW))
                std::cerr << "Mode E MOT slideshow: " << slide.Body.vecData.size() << " bytes" << std::endl;
        }
        if (p.fac == 1 && p.status.frame >= 0)
            std::cerr << "Mode E " << (p.mux.qam16 ? 16 : 4) << "-QAM, offset " << p.status.offsetHz
                      << " Hz" << (p.status.inverted ? ", inverted IQ" : "") << std::endl;
        for (int i = 0; i < 4; ++i) {
            auto& svc = p.mux.services[i];
            if (labels[i] == svc.label && signLanguages[i] == svc.packet.signLanguage) continue;
            labels[i] = svc.label;
            signLanguages[i] = svc.packet.signLanguage;
            if (labels[i].empty() && signLanguages[i].empty()) continue;
            auto label = labels[i];
            for (char& ch : label)
                if (static_cast<unsigned char>(ch) < 32 || ch == 127) ch = ' ';
            std::cerr << "Service " << i << " " << label << " stream " << svc.stream;
            if (!signLanguages[i].empty()) std::cerr << " sign-language=" << signLanguages[i];
            std::cerr << std::endl;
        }
    };
    try { return run(options,control); }
    catch (const std::exception&) { return 1; }
}
}
