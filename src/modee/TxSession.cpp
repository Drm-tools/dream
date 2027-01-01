// SPDX-License-Identifier: GPL-2.0-or-later
#include "TxSession.h"
#include "../sound/AacStream.h"
#include "MdiInput.h"
#include "../resample/TxClock.h"
#include "../datadecoding/DataEncoder.h"
#include "../DataIO.h"
#include "../sourcedecoders/AudioSuperframeWriter.h"
#include "../MSC/xheaacsuperframeenc.h"
#ifdef HAVE_SPEEX
#include "../resample/speexresampler.h"
#else
#include "../resample/caudioresample.h"
#endif
#include "../sourcedecoders/AudioCodec.h"
#include "../sound/soundfactory.h"
#include "../util/Settings.h"
#ifdef HAVE_SDR_TX
#include "../sound/SoapyTxSettings.h"
#endif
#ifdef HAVE_LIBSNDFILE
#include <sndfile.h>
#endif
#include <filesystem>
#include <cstring>
#include <fstream>
#include <iostream>
#include <stdexcept>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

namespace modee {
TxOptions::TxOptions(const CSettings& s)
    : file(s.Get("command","fileio")), input(s.Get("Transmitter","snddevin")),
      iqFile(s.Get("command","iq-out")), slide(s.Get("command","mode-e-slide")),
      mdi(s.Get("command","mdiin"))
{
#ifdef HAVE_DRTV_TX
    video = video_tx::fromSettings(s);
#endif
#if defined(QT_NETWORK_LIB) && defined(HAVE_LIBFDK_AAC)
    audioStream = s.Get("command","audio-stream");
    if (!audioStream.empty() && (!file.empty() || !mdi.empty() || !s.Get("command","video").empty()))
        throw std::invalid_argument("Choose one programme source (AAC stream, MDI, file or video)");
#endif
    const auto name = s.Get("command","mode-e-codec",std::string("auto"));
    if (name == "aac") audio.codec = Profile::AAC48;
    else if (name == "aac24") audio.codec = Profile::AAC24;
    else if (name == "he-aac") audio.codec = Profile::HE;
    else if (name == "he-aac-v2") audio.codec = Profile::HEv2;
    else if (name == "xhe-aac") audio.codec = Profile::XHE;
    audio.channels = s.Get("command","mode-e-channels",2);
    audio.kbps = s.Get("command","mode-e-bitrate",0);
    const int loudness = s.Get("Transmitter Service 1","xheloudness",int(CAudioParam::XHE_DEFAULT_LUFS));
    if (loudness >= CAudioParam::XHE_MIN_LUFS && loudness <= CAudioParam::XHE_MAX_LUFS)
        audio.loudness = loudness;
    service.label = s.Get("command","mode-e-label",service.label);
    service.serviceId = s.Get("command","mode-e-id",service.serviceId);
    service.qam16 = s.Get("command","mode-e-qam",4) == 16;
    service.protection = s.Get("command","mode-e-protection",2);
    service.robustSDC = s.Get("command","mode-e-robust-sdc",false);
#ifdef HAVE_SDR_TX
    loadSoapyTxCommand(radio,s);
#endif
}

// The GUI and both transmit paths use the same allocation. One kbit/s
// occupies 25 bytes per 200 ms. Each half must fit a whole logical frame.
AudioPlan planAudio(const Programme& p, const AudioOptions& audio)
{
    AudioPlan plan{};
    plan.codec = audio.resolved(p.qam16);
    const bool xhe = plan.codec == Profile::XHE;
    const int count = plan.codec == Profile::AAC48 ? 10 : 5;
    // Reserve room for the xHE header and up to 15 frame borders and CRCs.
    // The encoder refines the automatic rate once it knows the AU duration.
    plan.overhead = xhe ? 2 + 15*4 : count + drm_audio::headerBytes(count-1);
    const int available = std::min(p.availableBytes(),xhe ? 2048 : 4095);
    plan.maximum = (2*available-plan.overhead)/25;
    if (xhe) plan.maximum -= plan.maximum%2;
    if (audio.channels != 1 && audio.channels != 2)
        plan.error = "Select mono or stereo";
    else if (plan.codec == Profile::HEv2 && audio.channels != 2)
        plan.error = "HE-AAC v2 requires stereo";
    else if (audio.kbps < 0 || audio.kbps > plan.maximum)
        plan.error = "Audio exceeds the available capacity";
    else if (xhe && audio.kbps%2)
        plan.error = "xHE-AAC requires even kbit/s";
    if (!plan.error.empty()) return plan;
    plan.bytes = audio.kbps ? (25*audio.kbps + plan.overhead + 1)/2 : available;
    plan.bitrate = audio.kbps*1000;
    if (!plan.bitrate && !xhe)
        plan.bitrate = drm_audio::bitrate(2*plan.bytes-plan.overhead,count,200);
    return plan;
}

namespace {
constexpr int AudioRate = 48000;
constexpr int Block = AudioRate*2*4/10; // stereo samples per transmission superframe

struct Codecs {
    Codecs() { CAudioCodec::InitCodecList(); }
    ~Codecs() { CAudioCodec::UnrefCodecList(); }
};

class ProgrammeEncoder {
    std::unique_ptr<CDataEncoder> data;
    Codecs codecs;
    CAudioCodec* codec = nullptr;
    int bytes = 0, count = 0, payload = 0;
    unsigned long input = 0, capacity = 0;
    int channels = 2, muxSize = 0;
    bool downsample = false;
#ifdef HAVE_SPEEX
    SpeexResampler converter[2];
#else
    CAudioResample converter[2];
#endif
    CVector<_REAL> in, out;
    XHEAACSuperFrameEncoder xheMux;
    CVector<short> prepared, pcm;
    CVector<uint8_t> encoded;

    const short* prepare(const short* samples)
    {
        if (channels == 2 && !downsample) return samples;
        for (int c = 0; c < channels; ++c) {
            for (int i = 0; i < Block/4; ++i) {
                const int value = channels == 1 ? (int(samples[i*2])+samples[i*2+1])/2 : samples[i*2+c];
                if (downsample) in[i] = value;
                else prepared[i] = short(value);
            }
            if (downsample) {
                converter[c].Resample(in,out);
                for (int i = 0; i < out.Size(); ++i)
                    prepared[channels*i+c] = Real2Sample(out[i]);
            }
        }
        return prepared.data();
    }

    Bits superframe(const short* samples)
    {
        samples = prepare(samples);
        if (codec->EncIsStreaming()) {
            std::vector<std::vector<uint8_t>> units;
            if (!codec->EncProcess(samples,Block/4*channels,units))
                throw std::runtime_error("Mode E xHE-AAC encoding failed");
            for (const auto& unit : units) xheMux.push(unit);
            std::vector<uint8_t> frame;
            xheMux.build(frame);
            if (frame.size() != size_t(2*bytes))
                throw std::runtime_error("Invalid Mode E xHE-AAC superframe size");
            Bits bits;
            bits.reserve(frame.size()*8);
            for (uint8_t b : frame) append(bits,b,8);
            return bits;
        }

        // §5.4. One 200 ms audio superframe spans two 100 ms logical
        // frames. With equal protection all core CRCs precede the payload.
        Bits bits;
        std::vector<uint8_t> crcs(count);
        std::vector<int> lengths(count);
        std::vector<std::vector<uint8_t>> frames(count);
        int remaining = payload;
        for (int i = 0; i < count; ++i) {
            std::copy_n(samples+i*input,input,pcm.begin());
            int n = codec->Encode(pcm,input,encoded,capacity);
            if (n <= 1 || n > int(capacity)) throw std::runtime_error("DRM AAC encoding failed");
            // Spread FAAC padding across the superframe. At high rates a
            // silent programme can otherwise leave over 4095 bytes for
            // the last frame. Only the current frame has known SBR bits.
            const int target = remaining/(count-i);
            if (n-1 < target)
                n = codec->EncPadFrame(encoded,n,target+1);
            if (n <= 1 || n > int(capacity) || n-1 > remaining)
                throw std::runtime_error("DRM AAC payload exceeds the selected protection capacity");
            crcs[i] = encoded[0];
            lengths[i] = n-1;
            remaining -= lengths[i];
            frames[i].assign(encoded.begin()+1,encoded.begin()+n);
        }
        drm_audio::writeSuperframe(count,count-1,0,payload,true,lengths,crcs,frames,
            [&](unsigned value, int width) { append(bits,value,width); });
        bits.resize(16*bytes);
        return bits;
    }

public:
    ~ProgrammeEncoder() { if (codec) codec->EncClose(); }
    void open(TxOptions& options)
    {
        Programme& p = options.service;
        p.slideshow = !options.slide.empty();
        if (p.slideshow) {
            const std::filesystem::path path(options.slide);
            unsigned char header[8];
            if (!std::filesystem::is_regular_file(path) ||
                !std::ifstream(path,std::ios::binary).read(reinterpret_cast<char*>(header),sizeof(header)))
                throw std::runtime_error("Cannot read MOT slide");
            const bool png = std::memcmp(header,"\x89PNG\r\n\x1a\n",8) == 0;
            if (!png && !(header[0] == 0xff && header[1] == 0xd8 && header[2] == 0xff))
                throw std::runtime_error("Use a PNG or JPEG image for the MOT slide");
            if (std::filesystem::file_size(path) > 1024*1024)
                throw std::runtime_error("Choose an MOT slide of at most 1 MiB");
            data = std::make_unique<CDataEncoder>();
            data->GetSliShowEnc()->SetPathRemoval(true);
            data->GetSliShowEnc()->AddFileName(options.slide,png ? "png" : "jpg");
            CParameter params;
            params.Service[0].DataParam.iPacketLen = Programme::SlideBytes-3;
            data->Init(params);
        }
        const auto plan = planAudio(p,options.audio);
        if (!plan.error.empty()) throw std::runtime_error(plan.error);
        muxSize = muxBytes(p.qam16,p.protection);
        bytes = p.audioBytes = plan.bytes;
        channels = options.audio.channels;
        const bool xhe = plan.codec == Profile::XHE;
        downsample = plan.codec == Profile::AAC24;
        auto params = options.audio.parameters(p.qam16);
        codec = CAudioCodec::GetEncoder(params.eAudioCoding,true);
        if (!codec) throw std::runtime_error(xhe ? "No xHE-AAC encoder in this build" :
                                                  "No DRM AAC encoder in this build");
        const auto requested = params;
        codec->EncUpdate(params);
        if (params.eSBRFlag != requested.eSBRFlag || params.eAudioMode != requested.eAudioMode ||
            params.eAudioSamplRate != requested.eAudioSamplRate || !codec->EncOpen(params,input,capacity))
            throw std::runtime_error("Encoder does not support the selected Mode E profile");
        if (downsample) {
            in.Init(Block/4);
            out.Init(Block/8);
            for (int c = 0; c < channels; ++c) converter[c].Init(Block/4,_REAL(0.5));
        }
        const int samples = (downsample ? Block/8 : Block/4)*channels;
        if (channels == 1 || downsample) prepared.Init(samples);
        if (xhe) {
            if (!codec->EncStartStreaming(params,2*bytes,params.xHE_AAC_config,200,plan.bitrate))
                throw std::runtime_error("xHE-AAC cannot encode the selected channel count and bitrate");
            xheMux.init(2*bytes);
        } else {
            count = params.eAudioSamplRate == CAudioParam::AS_48KHZ ? 10 : 5;
            payload = 2*bytes-plan.overhead;
            if (input*count != unsigned(samples) || capacity < 2)
                throw std::runtime_error("Unsupported DRM AAC frame size");
            pcm.Init(int(input));
            encoded.Init(int(capacity));
            codec->EncSetBitrate(plan.bitrate);
            const int effective = codec->EncGetBitrate();
            if (!effective) throw std::runtime_error("Encoder rejected the selected bitrate");
            if (effective > 0 && options.audio.kbps && effective != plan.bitrate)
                throw std::runtime_error("Encoder adjusted " + std::to_string(plan.bitrate) +
                    " to " + std::to_string(effective) + " bit/s. Choose another bitrate or Automatic.");
        }
        std::cerr << "Mode E audio: " << channels << " channel(s), " << bytes
                  << " bytes/100 ms, MSC fill " << p.availableBytes()-bytes << " bytes" << std::endl;
        p.type9 = params.getType9Bytes();
    }

    LogicalFrames encode(const CVector<short>& samples)
    {
        LogicalFrames frames;
        for (int i = 0; i < 2; ++i) {
            auto bits = superframe(samples.data()+i*Block/2);
            auto mid = bits.begin()+8*bytes;
            frames[2*i].assign(bits.begin(),mid);
            frames[2*i+1].assign(mid,bits.end());
        }
        if (data) {
            CVector<_BINARY> packet;
            for (auto& frame : frames) {
                data->GeneratePacket(packet);
                frame.insert(frame.end(),packet.begin(),packet.end());
            }
        }
        // ES 201 980 §6.2.3. Fill belongs after all streams, including MOT.
        for (auto& frame : frames) frame.resize(8*muxSize,0);
        return frames;
    }
};

#ifdef HAVE_LIBSNDFILE
class ProgrammeFile {
    SF_INFO info{};
    std::unique_ptr<SNDFILE,decltype(&sf_close)> audio{nullptr,sf_close};
    int frames = Block/2;
    std::vector<short> raw;
#ifdef HAVE_SPEEX
    std::unique_ptr<SpeexResamplerState,decltype(&speex_resampler_destroy)>
        converter{nullptr,speex_resampler_destroy};
#else
    CAudioResample converter[2];
    CVector<_REAL> in, out;
#endif

public:
    explicit ProgrammeFile(const std::string& path)
    {
        audio.reset(sf_open(path.c_str(),SFM_READ,&info));
        if (!audio) throw std::runtime_error(std::string("Cannot open audio file: ") + sf_strerror(nullptr));
        if (info.channels != 1 && info.channels != 2)
            throw std::runtime_error("Expected mono or stereo audio, got " + std::to_string(info.channels) + " channels");
        if (info.samplerate == AudioRate) return;

        // A whole number of input frames must cover exactly 400 ms.
        const auto rate = std::to_string(info.samplerate) + " Hz";
#ifdef HAVE_SPEEX
        if (info.samplerate < 8000 || info.samplerate > 192000 || info.samplerate % 5)
            throw std::runtime_error("Unsupported audio rate " + rate + ". Use a standard rate from 8 to 192 kHz.");
        int error = RESAMPLER_ERR_SUCCESS;
        converter.reset(speex_resampler_init(info.channels,info.samplerate,AudioRate,6,&error));
        if (!converter || error != RESAMPLER_ERR_SUCCESS)
            throw std::runtime_error("Cannot resample " + rate);
        frames = info.samplerate * 2 / 5;
#else
        if (info.samplerate != 44100)
            throw std::runtime_error("Unsupported audio rate " + rate + ". Use 44.1 or 48 kHz, or enable SpeexDSP.");
        frames = 17640;
        for (int c = 0; c < info.channels; ++c)
            converter[c].Init(Block/2,info.samplerate,AudioRate);
        in.Init(frames);
        out.Init(Block/2);
#endif
        raw.resize(frames*info.channels);
    }

    bool read(CVector<short>& samples)
    {
        short* data = raw.empty() ? samples.data() : raw.data();
        const int n = int(sf_readf_short(audio.get(),data,frames));
        if (n < 0 || sf_error(audio.get())) throw std::runtime_error("Error reading audio file");
        std::fill(data+n*info.channels,data+frames*info.channels,0);
        if (!raw.empty()) {
#ifdef HAVE_SPEEX
            spx_uint32_t used = frames, produced = Block/2;
            const int error = speex_resampler_process_interleaved_int(converter.get(),
                raw.data(),&used,samples.data(),&produced);
            if (error != RESAMPLER_ERR_SUCCESS || used != unsigned(frames) || produced != Block/2)
                throw std::runtime_error("Audio resampler did not produce a complete 400 ms block");
#else
            for (int c = 0; c < info.channels; ++c) {
                for (int i = 0; i < frames; ++i) in[i] = raw[i*info.channels+c];
                converter[c].Resample(in,out);
                for (int i = 0; i < Block/2; ++i) samples[i*info.channels+c] = Real2Sample(out[i]);
            }
#endif
        }
        if (info.channels == 1)
            for (int i = Block/2-1; i >= 0; --i) samples[2*i] = samples[2*i+1] = samples[i];
        return n > 0;
    }
};
#endif

class Source {
#ifdef HAVE_LIBSNDFILE
    std::unique_ptr<ProgrammeFile> audio;
#endif
    std::unique_ptr<CSoundFactoryIn> devices;
    std::unique_ptr<CSoundInInterface> stream;
    CParameter parameters;
    CReadData input;
    bool pipe = false;
public:
    Source(const TxOptions& options, const std::atomic<bool>& stop)
    {
        parameters.SetNewAudSampleRate(AudioRate);
        parameters.FetchNewSampleRate();
        if (!options.file.empty()) {
#ifdef HAVE_LIBSNDFILE
            audio = std::make_unique<ProgrammeFile>(options.file);
            return;
#else
            throw std::runtime_error("Audio file input requires libsndfile. Use -I - for stereo PCM");
#endif
        }
        if (options.input == "-" && options.audioStream.empty()) {
            pipe = true;
#ifdef _WIN32
            _setmode(_fileno(stdin),_O_BINARY);
#endif
            return;
        }
#if defined(QT_NETWORK_LIB) && defined(HAVE_LIBFDK_AAC)
        if (!options.audioStream.empty()) {
            stream = makeAacStream(options.audioStream,stop);
            input.SetSoundInterface(stream.get());
        } else
#else
        (void)stop;
#endif
        {
            devices = std::make_unique<CSoundFactoryIn>(CSoundFactoryIn::Mode::Transmitter);
            std::string name = options.input;
            if (name.empty()) {
                std::vector<std::string> names, descriptions;
                devices->Enumerate(names,descriptions,name);
            }
            devices->SetItem(name);
            if (devices->InvalidAudioInput() || !devices->IsSoundCard() || !devices->GetItem())
                throw std::runtime_error("Select a sound card with -I or an audio file with -f");
            input.SetSoundInterface(devices->GetItem());
        }
#ifdef HAVE_SDR_TX
        if (!options.radio.device.empty()) input.SetAudioClock(options.radio.levels);
#endif
        input.OpenAudio(AudioRate,true);
    }
    ~Source() { input.Stop(); }
    bool live() const { return devices || stream; }

    void updateLevels(const CVector<short>& samples, TxControl& control)
    {
        input.UpdateMeters(samples);
        control.left = int(input.GetLevelMeterLeft());
        control.right = int(input.GetLevelMeterRight());
    }

    bool read(CVector<short>& samples)
    {
        samples.Reset(0);
#ifdef HAVE_LIBSNDFILE
        if (audio) return audio->read(samples);
#endif
        if (pipe) {
            std::cin.read(reinterpret_cast<char*>(samples.data()),Block*sizeof(short));
            if (std::cin.bad() || std::cin.gcount()%4)
                throw std::runtime_error("Expected interleaved stereo PCM16 on standard input");
            return std::cin.gcount() > 0;
        }
        if (!input.ReadAudio(parameters,samples)) throw std::runtime_error("Audio capture failed");
        return !stream || !input.InputEnded();
    }
};

class Output {
    std::ofstream file;
    bool rf = false;
#ifdef HAVE_SDR_TX
    SoapyTx sdr;
    CTxStereoResampler adaptive;
    bool resampling = false;
#endif
public:
    void open(const TxOptions& options)
    {
#ifdef HAVE_SDR_TX
        if (!options.radio.device.empty()) {
            sdr.open(options.radio,SampleRate,0);
            rf = true;
            return;
        }
#endif
        file.open(options.iqFile,std::ios::binary);
        if (!file) throw std::runtime_error("Cannot open I/Q output file");
    }
    double write(const SymbolsIQ& iq, std::optional<double> offset = std::nullopt)
    {
        double peak = 0;
        std::vector<float> samples;
        std::vector<unsigned char> data;
        if (rf) samples.reserve(2*iq.size());
        else data.reserve(8*iq.size());
        for (IQ x : iq) {
            peak = std::max(peak,std::abs(x));
            for (double v : {x.real(),x.imag()}) {
                if (!std::isfinite(v) || std::abs(v) >= 1.)
                    throw std::runtime_error("Mode E baseband signal clipped");
                if (rf) {
                    // Keep the former full-scale calibration without rounding to CS16.
                    samples.push_back(float(v * (32767.0 / 32768.0)));
                } else {
                    // .iq192 stores signed 32-bit I and Q, little endian.
                    const uint32_t word = uint32_t(std::lround(2147483647.*v));
                    for (int shift = 0; shift < 32; shift += 8)
                        data.push_back(uint8_t(word >> shift));
                }
            }
        }
#ifdef HAVE_SDR_TX
        if (rf) {
            if (offset) {
                // Keep both I/Q phases continuous even when the clock
                // correction returns to zero. File output is never resampled.
                CVector<float> block(int(samples.size()));
                std::copy(samples.begin(),samples.end(),block.begin());
                if (!resampling) adaptive.Init(block.Size());
                resampling = true;
                adaptive.Push(block,*offset);
                block.Init(int(adaptive.Samples()));
                if (adaptive.Pop(block)) sdr.write(&block[0],block.Size()/2);
            } else sdr.write(samples.data(),iq.size());
            return peak;
        }
#endif
        file.write(reinterpret_cast<const char*>(data.data()),data.size());
        if (!file) throw std::runtime_error("Error writing I/Q file");
        return peak;
    }
    unsigned underruns() const
    {
#ifdef HAVE_SDR_TX
        if (rf) return sdr.underruns();
#endif
        return 0;
    }
    void close(bool drain)
    {
#ifdef HAVE_SDR_TX
        if (rf) {
            sdr.close(drain);
            std::cerr << "Mode E SDR underruns: " << sdr.underruns() << std::endl;
            return;
        }
#endif
        file.close();
        if (!file) throw std::runtime_error("Error finalizing I/Q file");
    }
};
}

void transmit(TxOptions options, TxControl& control)
{
    bool rf = false;
#ifdef HAVE_SDR_TX
    rf = !options.radio.device.empty();
#endif
    if ((rf && !options.iqFile.empty()) || (!rf && options.iqFile.empty()))
        throw std::runtime_error("Select exactly one output: --iq-out file.iq192 or --sdr-tx device");
    if (!rf) {
        if (std::filesystem::path(options.iqFile).extension() != ".iq192")
            throw std::runtime_error("Use the .iq192 extension for Mode E output");
        if (!options.slide.empty() && std::filesystem::exists(options.iqFile) &&
            std::filesystem::equivalent(options.slide,options.iqFile))
            throw std::runtime_error("Choose an I/Q output different from the MOT slide");
        if (!options.file.empty() && std::filesystem::exists(options.iqFile) &&
            std::filesystem::equivalent(options.file,options.iqFile))
            throw std::runtime_error("Audio input and I/Q output must differ");
    }
    if (!options.mdi.empty()) {
        if (options.audio.codec != Profile::Auto || options.audio.kbps || options.audio.channels != 2)
            throw std::runtime_error("Set the audio profile on the MDI content server");
        if (!options.file.empty() || !options.slide.empty())
            throw std::runtime_error("MDI supplies all audio and data streams");
        if (!rf && std::filesystem::exists(options.iqFile) && std::filesystem::exists(options.mdi)
            && std::filesystem::equivalent(options.mdi,options.iqFile))
            throw std::runtime_error("MDI input and I/Q output must differ");
        Modulator modulator;
        Output output;
        control.mdiFrames = 0;
        readMdi(options.mdi,control.stop,rf,[&](const MdiSuperframe& sf, std::optional<double> offset) {
            auto iq = modulator.modulate(sf);
            if (control.stop) return;
            if (!control.mdiFrames) output.open(options);
            if (control.stop) return;
            output.write(iq,offset);
            control.qam = sf.qam16 ? 16 : 4;
            control.protection = sf.protection;
            control.mdiFrames += 4;
            control.underruns = output.underruns();
        });
        if (control.mdiFrames) output.close(!control.stop);
        std::cerr << "Mode E MDI TX " << control.mdiFrames << " logical frames" << std::endl;
        return;
    }
#ifdef HAVE_DRTV_TX
    if (options.video.enabled()) {
        const auto& v=options.video;
        if (!options.slide.empty() || !options.file.empty() || options.audio.codec!=Profile::Auto ||
            options.audio.kbps || options.audio.channels!=2)
            throw std::invalid_argument("Video supplies its own audio and data streams");
        if (!rf && v.source==video_tx::Options::Source::File &&
            std::filesystem::exists(options.iqFile) && std::filesystem::equivalent(v.path,options.iqFile))
            throw std::invalid_argument("Video input and I/Q output must differ");
        auto& p=options.service;
        video_tx::Programme programme(v,true,muxBytes(p.qam16,p.protection),control.stop);
        p.audioBytes=programme.plan().audioBytes;
        p.videoBytes=programme.plan().videoBytes;
        p.signLanguage=v.signLanguage;
        p.type9=programme.audio().getType9Bytes();
        Modulator modulator(p);
        Output output;
        if (rf) output.open(options);
        using Clock = video_tx::Programme::Clock;
        programme.start(rf ? Clock::SDR : Clock::System);
        bool written=false;
        while (!control.stop && !programme.finished()) {
            LogicalFrames frames;
            for (auto& bits : frames) {
                for (uint8_t b : programme.next()) append(bits,b,8);
                if (control.stop) break;
            }
            if (control.stop) break;
            auto iq=modulator.modulate(frames);
            if (!written && !rf) output.open(options);
            output.write(iq);
            written=true;
            control.underruns=output.underruns();
        }
        if (rf || written) output.close(!control.stop);
        return;
    }
#endif
    ProgrammeEncoder encoder;
    encoder.open(options);
    Modulator modulator(options.service);
    Source source(options,control.stop);
    Output output;
    CVector<short> audio(Block);
    // SDR setup can take several seconds. Finish it before starting the
    // capture clock, or the live queue overflows during device calibration.
    // SoapyTx activates the stream only when we submit the first I/Q.
    const bool prepareRadio = rf && source.live();
    if (prepareRadio && !control.stop) output.open(options);
    int blocks = 0;
    double peak = 0;
    // At EOF drain the encoder and the five delayed interleaver branches.
    // The last full block also gives receivers enough lookahead to close
    // the final 200 ms audio superframe. An explicit stop skips draining.
    int flush = 0;
    while (!control.stop) {
        // Preserve the filter tail in the first drain block at file EOF.
        if (flush) audio.Reset(0);
        if (flush || !source.read(audio)) {
            if (!blocks) throw std::runtime_error("Empty audio input");
            if (++flush > 3) break;
        }
        source.updateLevels(audio,control);
        auto iq = modulator.modulate(encoder.encode(audio));
        if (control.stop) break;
        if (!blocks && !prepareRadio) output.open(options);
        peak = std::max(peak,output.write(iq));
        ++blocks;
        control.underruns = output.underruns();
    }
    if (blocks) output.close(!control.stop);
    std::cerr << "Mode E TX " << (options.service.qam16 ? 16 : 4) << "-QAM EEP "
              << options.service.protection << ", " << blocks << " superframes, "
              << blocks*0.4 << " s, peak " << peak << std::endl;
}

int txConsole(const CSettings& settings)
{
    try {
        TxControl control;
        transmit(TxOptions(settings),control);
        return 0;
    } catch (const CGenErr& e) {
        std::cerr << "Mode E TX: " << e.strError << std::endl;
    } catch (const std::exception& e) {
        std::cerr << "Mode E TX: " << e.what() << std::endl;
    }
    return 1;
}
}
