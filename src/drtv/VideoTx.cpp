// SPDX-License-Identifier: GPL-2.0-or-later
#include "../DRMApplicationIds.h"
#include "VideoTx.h"
#include <drtv/live.hpp>
#include <drtv/xhe.hpp>
#include <QProcess>
#include <QFileInfo>
#include <QUrl>
#undef slots // drtv::LiveStats::slots
extern "C" {
#include <libavformat/avformat.h>
#include <libavutil/intreadwrite.h>
}
#include "../util/Settings.h"
#include "../Parameter.h"
#include "../sourcedecoders/AudioSuperframeWriter.h"
#include "../sourcedecoders/fdk_aac_enc_codec.h"
#ifdef HAVE_LIBFDK_XHE_AAC
#include "../sourcedecoders/xhe_aac_codec.h"
#include "../MSC/xheaacsuperframeenc.h"
#endif
#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <iostream>
#include <numeric>
#include <stdexcept>
#include <thread>

namespace video_tx {
using namespace std::chrono_literals;

Options fromSettings(const CSettings& s)
{
    Options o;
    o.signLanguage = s.Get("command","video-sign-language");
    o.xhe = s.Get("command","video-audio") == "xhe-aac";
    const auto name = s.Get("command","video-codec");
    const bool hevc = drtv::hevc_available();
    if (name == "hevc" && !hevc)
        throw std::invalid_argument("8-bit libx265 unavailable in libdrtv");
    if (name == "hevc" || (name.empty() && hevc)) o.codec = Options::Codec::HEVC;
    else if (name.empty() || name == "vvc") o.codec = Options::Codec::VVC;
    const int reserve = s.Get("command","video-buffer",-1);
    o.customBuffer = reserve >= 0;
    o.buffer = o.customBuffer ? unsigned(reserve) : Options::reserve(o.codec);
    o.path = s.Get("command","video");
    if (!o.enabled()) return o;
    if (!s.Get("command","mdiin").empty() || !s.Get("command","fileio").empty())
        throw std::invalid_argument("Video already supplies both audio and data");
    const auto kind = s.Get("command","video-source");
    if (kind == "camera") o.source = Options::Source::Camera;
    if (kind == "stream") o.source = Options::Source::Stream;
    o.microphone = s.Get("command","video-mic",o.microphone);
    const bool wide = s.Get("command","mode-e",false);
    auto pair = [](std::string value, char sep, unsigned& x, unsigned& y) {
        const auto parts = QString::fromStdString(value).split(sep);
        if (parts.size()!=2 || !(x=parts[0].toUInt()) || !(y=parts[1].toUInt()) || x>65535 || y>65535)
            throw std::invalid_argument("Invalid video dimensions or aspect ratio");
    };
    pair(s.Get("command","video-size",std::string(wide?"336x188":"160x120")),'x',o.width,o.height);
    pair(s.Get("command","video-dar",std::string(wide?"16:9":"4:3")),':',o.aspectX,o.aspectY);
    o.pictures = s.Get("command","video-pictures",wide ? 30 : 16);
    o.qp = s.Get("command","video-qp", Options::initialQp(o.codec,wide));
    o.loop = s.Get("command","video-loop",false);
    return o;
}

Plan allocation(bool wide, int bytes, bool xhe)
{
    // One mono AAC superframe spans two Mode E frames or one DRM30 frame.
    // Mode E carries 250 bytes of 10 kbit/s audio plus five CRCs and six
    // header bytes per 200 ms. Round up to two equal logical frames.
    const int modeEAudio = (250 + 5 + drm_audio::headerBytes(4) + 1)/2;
    // 411 bytes give an 8 kbit/s AAC payload plus 11 bytes of overhead.
    // Mode B 10 kHz protection 1 has 1048 bytes available in total.
    // Allow room for the xHE-AAC directory, CRCs and reservoir at 10 kbit/s.
    // Narrow DRM30 uses a smaller allocation and a 6 kbit/s USAC encoder.
    const int audio = xhe ? (wide ? 140 : (bytes >= 1180 ? 560 : 411))
                           : wide ? modeEAudio
                           : (bytes >= 1277 ? 657 : bytes >= 1051 ? 431 : 411);
    // Keep the tested minimum video capacities for the two channel widths.
    if (bytes-audio < (wide ? 248 : 620))
        throw std::invalid_argument("Insufficient MSC capacity for video ("+std::to_string(bytes)+
            " bytes). Increase the constellation or reduce protection.");
    return {audio, bytes-audio};
}

namespace {
drtv::Video raster(const Options& o)
{
    drtv::Video spec{o.width,o.height,o.pictures,o.qp,4};
    spec.input_bytes();
    if (!o.aspectX || !o.aspectY || o.aspectX>65535 || o.aspectY>65535)
        throw std::invalid_argument("Invalid display aspect ratio");
    const unsigned x=o.aspectX*o.height, y=o.aspectY*o.width, d=std::gcd(x,y);
    spec.sar={x/d,y/d};
    spec.sar.validate();
    return spec;
}

// FFmpeg produces a single timestamped pipe for both capture clocks. Only the
// reader thread touches QProcess, including while cancelling a stalled source.
class Capture {
    QProcess process;
    AVFormatContext* format = nullptr;
    AVIOContext* io = nullptr;
    AVPacket* packet = nullptr;
    const std::atomic<bool>& cancel;
    const std::atomic<bool>& stop;
    static int read(void* opaque, uint8_t* dest, int bytes)
    {
        auto& self = *static_cast<Capture*>(opaque);
        auto& p = self.process;
        while (!self.cancel && !self.stop) {
            if (p.bytesAvailable()) {
                const auto n=p.read(reinterpret_cast<char*>(dest),bytes);
                return n>0 ? int(n) : AVERROR(EIO);
            }
            if (p.state()==QProcess::NotRunning) return AVERROR_EOF;
            p.waitForReadyRead(50);
        }
        return AVERROR_EXIT;
    }
public:
    Capture(const std::atomic<bool>& c, const std::atomic<bool>& s) : cancel(c), stop(s) {}
    ~Capture()
    {
        if (process.state()!=QProcess::NotRunning) {
            process.kill();
            process.waitForFinished(2000);
        }
        av_packet_free(&packet);
        avformat_close_input(&format);
        if (io) av_freep(&io->buffer);
        avio_context_free(&io);
    }
    void open(const Options& o, const drtv::Video& spec, int rate)
    {
        QStringList args{"-nostdin","-v","error"};
        const auto path=QString::fromStdString(o.path);
        QString audio="0:a:0";
        switch (o.source) {
        case Options::Source::File:
            if (!QFileInfo(path).isFile()) throw std::runtime_error("Select an existing video file");
            if (o.loop) args << "-stream_loop" << "-1";
            args << "-i" << QFileInfo(path).absoluteFilePath();
            break;
        case Options::Source::Stream:
            if (!QStringList{"http","https","rtsp","rtmp"}.contains(QUrl(path).scheme()))
                throw std::runtime_error("Use an HTTP, HTTPS, RTSP or RTMP video stream");
            args << "-i" << path;
            break;
        case Options::Source::Camera: {
            const auto mic = QString::fromStdString(o.microphone);
            const bool pulse = mic.startsWith("pulse:");
            if (pulse && mic.size() == 6)
                throw std::invalid_argument("Specify a PulseAudio source or pulse:default");
            args << "-thread_queue_size" << "32" << "-use_wallclock_as_timestamps" << "1"
                 << "-f" << "v4l2" << "-i" << path << "-thread_queue_size" << "512"
                 << "-isync" << "0" << "-use_wallclock_as_timestamps" << "1"
                 << "-f" << (pulse ? "pulse" : "alsa") << "-i" << (pulse ? mic.mid(6) : mic);
            audio="1:a:0";
            break;
        }
        }
        // Fit to the display rectangle before setting the coded sample aspect.
        const auto vf=QString("fps=%1/2:start_time=0,scale=w='min(%2,max(2,trunc(%3*dar/(%4/%5)/2)*2))'"
            ":h='min(%3,max(2,trunc(%2*(%4/%5)/dar/2)*2))',pad=%2:%3:(ow-iw)/2:(oh-ih)/2,setsar=%4/%5:max=65535")
            .arg(o.pictures).arg(o.width).arg(o.height).arg(spec.sar.width).arg(spec.sar.height);
        args << "-map" << "0:v:0" << "-map" << audio << "-vf" << vf
             << "-pix_fmt" << "yuv420p" << "-c:v" << "rawvideo"
             << "-af" << QString("aresample=%1:async=1000:first_pts=0").arg(rate) << "-ac" << "1"
             << "-c:a" << "pcm_s16le" << "-f" << "nut" << "pipe:1";
        process.setProcessChannelMode(QProcess::ForwardedErrorChannel);
        process.start("ffmpeg",args,QIODevice::ReadOnly);
        if (!process.waitForStarted(3000)) throw std::runtime_error("Cannot launch ffmpeg. Check PATH.");
        format=avformat_alloc_context();
        packet=av_packet_alloc();
        if (!format || !packet) throw std::bad_alloc();
        auto* buffer=static_cast<uint8_t*>(av_malloc(32768));
        if (!buffer) throw std::bad_alloc();
        io=avio_alloc_context(buffer,32768,0,this,read,nullptr,nullptr);
        if (!io) { av_free(buffer); throw std::bad_alloc(); }
        format->pb=io;
        format->flags|=AVFMT_FLAG_CUSTOM_IO;
        if (avformat_open_input(&format,nullptr,av_find_input_format("nut"),nullptr)<0 || format->nb_streams!=2)
            throw std::runtime_error("Cannot capture video. Check that the source has both video and audio.");
        const auto v=format->streams[0]->codecpar;
        const auto a=format->streams[1]->codecpar;
        if (v->codec_id!=AV_CODEC_ID_RAWVIDEO || v->codec_tag!=MKTAG('I','4','2','0') ||
            v->width!=int(o.width) || v->height!=int(o.height) ||
            a->codec_id!=AV_CODEC_ID_PCM_S16LE || a->sample_rate!=rate || a->ch_layout.nb_channels!=1)
            throw std::runtime_error("Invalid capture format. Expected I420 and mono PCM.");
    }
    AVPacket* next(unsigned pictures, uint64_t& index)
    {
        av_packet_unref(packet);
        const int rc=av_read_frame(format,packet);
        if (cancel || stop) return nullptr;
        if (rc==AVERROR_EOF && process.exitStatus()==QProcess::NormalExit && !process.exitCode())
            return nullptr;
        if (rc<0 || packet->pts<0 || packet->size<=0 || packet->flags&AV_PKT_FLAG_CORRUPT ||
            (packet->stream_index!=0 && packet->stream_index!=1))
            throw std::runtime_error("Video capture failed or delivered invalid timestamps");
        const auto tb=format->streams[packet->stream_index]->time_base;
        const auto grid=packet->stream_index ? AVRational{1,48000} : AVRational{2,int(pictures)};
        const auto pos=av_rescale_q(packet->pts,tb,grid);
        if (pos<0 || av_rescale_q(pos,grid,tb)!=packet->pts)
            throw std::runtime_error("Invalid timestamp on the A/V input clock");
        index=uint64_t(pos);
        return packet;
    }
};
}

struct Programme::State {
    const Options options;
    const bool wide;
    const Plan allocation;
    const int capacity;
    const unsigned stride; // libdrtv uses a 48 kHz timeline even for 24 kHz input
    const drtv::Video spec;
    const drtv::Profile profile;
    std::atomic<bool>& stop;
    std::atomic<bool> cancel{false};
    CAudioParam audio;
    FdkAacEncCodec codec;
#ifdef HAVE_LIBFDK_XHE_AAC
    drtv::XheTiming timing;
    XheAacCodec usac;
    XHEAACSuperFrameEncoder xheMux;
#endif
    unsigned long input=0, maximum=0;
    CVector<short> samples;
    CVector<uint8_t> encoded;
    std::vector<uint8_t> superframe;
    std::unique_ptr<drtv::Live> live;
    std::thread reader;
    std::mutex lock;
    std::condition_variable ready;
    bool primed=false;
    std::exception_ptr failure;
    std::atomic<uint64_t> end{UINT64_MAX};
    uint64_t frame=0;
    Clock clock = Clock::System;
    std::chrono::steady_clock::time_point epoch;
    CParameter* parameters=nullptr;
    CService saved;
    CStream streams[2];
    size_t savedAudio=0, savedData=0;

    State(const Options& o, bool e, int bytes, std::atomic<bool>& stopped)
        : options(o), wide(e), allocation(video_tx::allocation(e,bytes,o.xhe)), capacity(bytes),
          stride(!o.xhe && (e || allocation.audioBytes<657) ? 2 : 1), spec(raster(o)),
          profile{e ? 9000u : 36000u, 0, e ? 2u : 0u,
                  o.codec == Options::Codec::HEVC ? drtv::Format::hevc : drtv::Format::vvc,
                  unsigned(allocation.videoBytes)},
          stop(stopped)
    {
        audio.iStreamID=0;
        audio.eAudioMode=CAudioParam::AM_MONO;
        unsigned delay=0;
        int rate=0;
        if (o.xhe) {
#ifdef HAVE_LIBFDK_XHE_AAC
            audio.eAudioCoding=CAudioParam::AC_xHE_AAC;
            audio.eSBRFlag=CAudioParam::SB_NOT_USED;
            audio.eAudioSamplRate=CAudioParam::AS_48KHZ;
            const int size=allocation.audioBytes*(wide ? 2 : 1);
            rate=(!wide && size<560) ? 6000 : 10000;
            if (!usac.EncOpen(audio,input,maximum) ||
                !usac.EncStartStreaming(audio,size,audio.xHE_AAC_config,wide ? 200 : 400,rate))
                throw std::runtime_error("Cannot start the DRTV xHE-AAC encoder at this bitrate");
            xheMux.init(unsigned(size));
            // USAC waits for lookahead before emitting its first AU. Advance
            // only the leading priming samples present in decoded PCM.
            delay=usac.primingSamples();
#else
            throw std::runtime_error("DRTV xHE-AAC requires the FDK USAC encoder");
#endif
        } else {
            audio.eAudioCoding=CAudioParam::AC_AAC;
            // FDK cannot encode 10 kbit/s SBR with the 24 kHz Mode E core.
            audio.eSBRFlag=wide ? CAudioParam::SB_NOT_USED : CAudioParam::SB_USED;
            audio.eAudioSamplRate=!wide && stride==2 ? CAudioParam::AS_12KHZ : CAudioParam::AS_24KHZ;
            if (!codec.CanEncode(audio.eAudioCoding) || !codec.EncOpen(audio,input,maximum) || input!=(wide ? 960u : 1920u))
                throw std::runtime_error("Video requires the DRM AAC encoder from FDK");
            const int count=stride==2 ? 5 : 10;
            const int payload=allocation.audioBytes*(wide?2:1)-count-drm_audio::headerBytes(count-1);
            const int bitrate=drm_audio::bitrate(payload,count,wide?200:400);
            codec.EncSetBitrate(bitrate);
            if (codec.EncGetBitrate()<=0 || codec.EncGetBitrate()>bitrate)
                throw std::runtime_error("AAC does not fit the selected audio allocation");
            samples.Init(int(input));
            encoded.Init(int(maximum));
            rate=codec.EncGetBitrate();
            delay=codec.encoderDelay()*stride;
        }
        live=std::make_unique<drtv::Live>(profile,spec,1,delay,o.buffer);
        std::cerr << "DRTV MSC " << bytes << " bytes, " << o.width << "x" << o.height << " " << o.pictures/2.
                  << " fps, " << (o.codec == Options::Codec::HEVC ? "HEVC " : "VVC ") << (o.xhe ? "xHE-AAC " : wide ? "AAC-LC " : "HE-AAC ")
                  << rate << " bit/s, encoder advance " << delay << " samples, " << profile.budget()
                  << " bytes/2 s, programme delay " << 6+o.buffer << " s" << std::endl;
    }
    ~State()
    {
        cancel=true;
        if (reader.joinable()) reader.join();
        if (parameters) {
            parameters->Service[0]=saved;
            parameters->Stream[0]=streams[0];
            parameters->Stream[1]=streams[1];
            parameters->iNumAudioService=savedAudio;
            parameters->iNumDataService=savedData;
        }
    }

    void signalReady()
    {
        std::lock_guard<std::mutex> guard(lock);
        primed=true;
        ready.notify_one();
    }
    template<class Submit>
    void feed(Submit submit)
    {
        while (!stop && !cancel && !submit()) {
            signalReady();
            std::this_thread::sleep_for(5ms);
        }
    }
    void ingest()
    {
        Capture capture(cancel,stop);
        capture.open(options,spec,48000/int(stride));
        std::vector<int16_t> pcm;
        std::vector<uint8_t> picture;
        uint64_t pos=0, pictures=0, audioEnd=0;
        while (!stop && !cancel) {
            auto* p=capture.next(spec.pictures,pos);
            if (!p) break;
            if (p->stream_index==0) {
                if (size_t(p->size)!=spec.input_bytes()/spec.pictures)
                    throw std::runtime_error("Unexpected I420 frame size");
                feed([&]{return live->picture(pos,p->data,p->size);});
                pictures=pos+1;
                picture.assign(p->data,p->data+p->size);
                if (options.monitor && pos%std::max(1u,spec.pictures/12)==0) {
                    std::lock_guard<std::mutex> guard(options.monitor->lock);
                    options.monitor->preview=picture;
                }
            } else {
                if (p->size%2 || p->size>96000/int(stride)) throw std::runtime_error("Invalid PCM packet");
                // FFmpeg performs the band-limited conversion. Repeat the 24 kHz
                // samples in the 48 kHz ring and select the first of each pair.
                pcm.resize((p->size/2)*stride);
                for (size_t i=0;i<pcm.size();i+=stride)
                    std::fill_n(pcm.data()+i,stride,int16_t(AV_RL16(p->data+2*(i/stride))));
                feed([&]{return live->audio(pos,pcm.data(),pcm.size());});
                audioEnd=pos+pcm.size();
            }
        }
        if (cancel || stop) return;
        if (!pictures || !audioEnd) throw std::runtime_error("Empty audio or video stream");
        // Close the last prediction interval before draining a finite source.
        while (pictures%spec.pictures && !cancel && !stop) {
            feed([&]{return live->picture(pictures,picture.data(),picture.size());});
            ++pictures;
        }
        const uint64_t intervals=std::max<uint64_t>(pictures/spec.pictures,(audioEnd+95999)/96000);
        end=(intervals+3+options.buffer/2)*profile.frames()+(wide?16:8);
    }

    void encodeAudio(const std::vector<int16_t>& pcm)
    {
        const int count=stride==2 ? 5 : 10;
        const int bytes=allocation.audioBytes*(wide?2:1);
#ifdef HAVE_LIBFDK_XHE_AAC
        if (options.xhe) {
            if (pcm.size()!=(wide ? 9600u : 19200u))
                throw std::runtime_error("Invalid DRTV xHE-AAC input length");
            std::vector<std::vector<uint8_t>> units;
            if (!usac.EncProcess(pcm.data(),pcm.size(),units))
                throw std::runtime_error("DRTV xHE-AAC encoding failed");
            for (const auto& unit : units) xheMux.push(unit);
            xheMux.build(superframe);
            if (superframe.size()!=size_t(bytes))
                throw std::runtime_error("Invalid DRTV xHE-AAC superframe size");
            if (options.monitor) {
                int peak=0;
                for (auto sample : pcm) peak=std::max(peak,std::abs(int(sample)));
                options.monitor->level=peak ? int(20*std::log10(peak/32768.)) : -100;
            }
            return;
        }
#endif
        const int payload=bytes-count-drm_audio::headerBytes(count-1);
        if (pcm.size()!=count*input*stride) throw std::runtime_error("Invalid DRTV audio block");
        std::vector<int> lengths(count);
        std::vector<uint8_t> crc(count);
        std::vector<std::vector<uint8_t>> frames(count);
        int remaining=payload, peak=0;
        for (int i=0;i<count;++i) {
            for (unsigned j=0;j<input;++j) samples[j]=pcm[(input*i+j)*stride];
            for (unsigned j=0;j<input;++j) peak=std::max(peak,std::abs(int(samples[j])));
            const int n=codec.Encode(samples,input,encoded,maximum);
            if (n<=1 || n>int(maximum) || n-1>remaining)
                throw std::runtime_error("DRTV AAC superframe overflow");
            crc[i]=encoded[0];
            lengths[i]=n-1;
            remaining-=n-1;
            frames[i].assign(encoded.begin()+1,encoded.begin()+n);
        }
        if (options.monitor) options.monitor->level=peak ? int(20*std::log10(peak/32768.)) : -100;
        superframe.assign(bytes,0);
        unsigned k=0;
        drm_audio::writeSuperframe(count,count-1,0,payload,true,lengths,crc,frames,
            [&](unsigned value,int width) {
                while (width--) {
                    superframe.at(k/8)|=((value>>width)&1)<<(7-k%8);
                    ++k;
                }
            });
    }
    void report()
    {
        const auto s=live->stats();
        const auto text=std::to_string(s.encoded)+" encoded · "+std::to_string(s.pictures/2)+(s.pictures%2 ? ".5" : "")+
            " fps · QP "+std::to_string(s.qp)+" · "+std::to_string(s.slots)+"/"+
            std::to_string(profile.budget())+" bytes · "+std::to_string(s.overflow+s.replaced+s.late)+" dropped";
        std::cerr<<"DRTV frame="<<frame<<" "<<text<<std::endl;
        if (options.monitor) {
            std::lock_guard<std::mutex> guard(options.monitor->lock);
            options.monitor->status=text;
        }
    }
};

Programme::Programme(const Options& o,bool wide,int bytes,std::atomic<bool>& stop)
    : state(std::make_unique<State>(o,wide,bytes,stop)) {}
Programme::~Programme()=default;
const CAudioParam& Programme::audio() const { return state->audio; }
Plan Programme::plan() const { return state->allocation; }
bool Programme::finished() const { return state->frame>=state->end; }

void Programme::configure(CParameter& p)
{
    auto& s=*state;
    s.saved=p.Service[0];
    s.streams[0]=p.Stream[0];
    s.streams[1]=p.Stream[1];
    s.savedAudio=p.iNumAudioService;
    s.savedData=p.iNumDataService;
    s.parameters=&p;
    p.iNumAudioService=1;
    p.iNumDataService=0;
    p.Service[0].eAudDataFlag=CService::SF_AUDIO;
    p.Service[0].AudioParam=s.audio;
    auto& data=p.Service[0].DataParam;
    data=CDataParam();
    data.iStreamID=1;
    data.eAppDomain=CDataParam::AD_DRM_SPEC_APP;
    data.ePacketModInd=CDataParam::PM_SYNCHRON_STR_MODE;
    data.iUserAppIdent=drmapp::Video;
    data.signLanguage=s.options.signLanguage;
    p.Stream[0].iLenPartA=p.Stream[1].iLenPartA=0;
    p.Stream[0].iLenPartB=s.allocation.audioBytes;
    p.Stream[1].iLenPartB=s.allocation.videoBytes;
}

void Programme::start(Clock clock)
{
    auto& s=*state;
    s.clock=clock;
    s.reader=std::thread([&s] {
        try { s.ingest(); }
        catch (...) {
            std::lock_guard<std::mutex> guard(s.lock);
            s.failure=std::current_exception();
        }
        s.signalReady();
    });
    std::unique_lock<std::mutex> guard(s.lock);
    const auto deadline=std::chrono::steady_clock::now()+15s;
    while (!s.primed && !s.stop) {
        if (std::chrono::steady_clock::now()>deadline)
            throw std::runtime_error("Timed out waiting for video and audio");
        s.ready.wait_for(guard,50ms);
    }
    if (s.failure && !s.stop) std::rethrow_exception(s.failure);
    s.epoch=std::chrono::steady_clock::now();
}

std::vector<uint8_t> Programme::next()
{
    auto& s=*state;
    // SoapyTx blocks on a bounded queue. Let it keep a complete block
    // ready instead of delaying each logical frame until its wall-clock slot.
    if (s.clock==Clock::System) {
        const auto target=s.epoch+std::chrono::milliseconds(s.frame*(s.wide?100:400));
        while (!s.stop && std::chrono::steady_clock::now()<target)
            std::this_thread::sleep_for(5ms);
    }
    {
        std::lock_guard<std::mutex> guard(s.lock);
        if (s.failure && !s.stop) std::rethrow_exception(s.failure);
    }
    auto f=s.live->next();
    if (!f.pcm.empty()) s.encodeAudio(f.pcm);
    const auto n=s.allocation.audioBytes;
    const auto begin=s.superframe.begin()+(s.wide && s.frame%2 ? n : 0);
    std::vector<uint8_t> bytes(s.capacity);
    std::copy_n(begin,n,bytes.begin());
#ifdef HAVE_LIBFDK_XHE_AAC
    if (s.options.xhe)
        s.timing.stamp(f.video.packets,s.frame,s.wide,bytes.front(),s.usac.samplesPerUnit);
#endif
    std::copy(f.video.packets.begin(),f.video.packets.end(),bytes.begin()+n);
    if (s.frame%s.profile.frames()==0) s.report();
    ++s.frame;
    if (finished() && !s.stop && !s.live->stats().encoded)
        throw std::runtime_error("No video interval fitted the bearer. Reduce the raster or increase the MSC capacity.");
    return bytes;
}
}
