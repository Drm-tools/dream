// SPDX-License-Identifier: GPL-2.0-or-later
#include "VideoDecoder.h"
#ifdef HAVE_VVDEC
#include <vvdec/vvdec.h>
#endif
#ifdef HAVE_HEVC
extern "C" {
#include <libavcodec/avcodec.h>
}
#endif
#include <algorithm>
#include <iterator>
#include <stdexcept>

namespace drmvideo {
namespace {
template<typename Sample>
Picture convert420(unsigned width, unsigned height, double sar, bool full, bool hd,
                   uint64_t pts, Codec codec, Sample sample)
{
    QImage rgb(int(width),int(height),QImage::Format_RGB32);
    if (rgb.isNull()) throw std::bad_alloc();
    // Fixed-point Y'CbCr conversion, default to studio-range BT.601 for SD.
    const int rv=hd ? (full?403:459) : (full?359:409);
    const int gu=hd ? (full?48:55) : (full?88:100);
    const int gv=hd ? (full?120:136) : (full?183:208);
    const int bu=hd ? (full?475:541) : (full?454:516);
    auto clip=[](int v){ return std::clamp((v+128)/256,0,255); };
    for (unsigned y=0; y<height; ++y) {
        auto* row=reinterpret_cast<QRgb*>(rgb.scanLine(int(y)));
        for (unsigned x=0; x<width; ++x) {
            const int l=(sample(0,x,y)-(full?0:16))*(full?256:298);
            const int u=sample(1,x/2,y/2)-128, v=sample(2,x/2,y/2)-128;
            row[x]=qRgb(clip(l+rv*v),clip(l-gu*u-gv*v),clip(l+bu*u));
        }
    }
    return {std::move(rgb),std::clamp(double(width)/height*sar,0.25,4.),pts,codec};
}

#ifdef HAVE_VVDEC
double sampleAspect(const vvdecVui* vui)
{
    if (!vui || !vui->aspectRatioInfoPresentFlag) return 1.;
    if (vui->aspectRatioIdc == 255 && vui->sarWidth > 0 && vui->sarHeight > 0)
        return double(vui->sarWidth)/vui->sarHeight;
    static constexpr double ratios[] = {1.,1.,12./11,10./11,16./11,40./33,24./11,
        20./11,32./11,80./33,18./11,15./11,64./33,160./99,4./3,1.5,2.};
    return vui->aspectRatioIdc >= 0 && vui->aspectRatioIdc <= 16
        ? ratios[vui->aspectRatioIdc] : 1.;
}

Picture convert(const vvdecFrame& frame)
{
    if (!frame.ctsValid || !frame.width || frame.width>960 || !frame.height || frame.height>576 ||
        frame.numPlanes!=3 || frame.colorFormat!=VVDEC_CF_YUV420_PLANAR ||
        (frame.bitDepth!=8 && frame.bitDepth!=10))
        throw std::runtime_error("Unsupported VVC picture");
    const auto* vui = frame.picAttributes ? frame.picAttributes->vui : nullptr;
    const bool full = vui && vui->videoFullRangeFlag;
    const bool hd = vui && vui->colourDescriptionPresentFlag && vui->matrixCoefficients==1;
    const auto sample = [&](int plane, unsigned x, unsigned y) {
        const auto& p = frame.planes[plane];
        const auto* row = p.ptr + size_t(y)*p.stride;
        return frame.bitDepth==8 ? int(row[x]) : int(reinterpret_cast<const uint16_t*>(row)[x]>>2);
    };
    for (unsigned i=0; i<3; ++i) {
        const auto& p=frame.planes[i];
        if (!p.ptr || p.width < (i ? (frame.width+1)/2 : frame.width) ||
            p.height < (i ? (frame.height+1)/2 : frame.height) ||
            p.bytesPerSample!=(frame.bitDepth==8 ? 1u : 2u) || p.stride<p.width*p.bytesPerSample)
            throw std::runtime_error("Invalid VVC plane");
    }
    return convert420(frame.width,frame.height,sampleAspect(vui),full,hd,frame.cts,Codec::VVC,sample);
}
#endif
#ifdef HAVE_HEVC
Picture convert(const AVFrame& f, uint64_t pts)
{
    if (f.format!=AV_PIX_FMT_YUV420P || f.width<=0 || f.height<=0 ||
        f.width>960 || f.height>576 || f.pts!=int64_t(pts))
        throw std::runtime_error("Expected 8-bit 4:2:0 HEVC in display order");
    const auto ratio = f.sample_aspect_ratio;
    const double sar = ratio.num>0 && ratio.den>0 ? av_q2d(ratio) : 1.;
    return convert420(f.width,f.height,sar,f.color_range==AVCOL_RANGE_JPEG,
                      f.colorspace==AVCOL_SPC_BT709,pts,Codec::HEVC,
                      [&](int plane, unsigned x, unsigned y) {
                          return int(f.data[plane][ptrdiff_t(y)*f.linesize[plane]+x]);
                      });
}
#endif
}

bool Decoder::supports(Codec codec)
{
#ifdef HAVE_HEVC
    if (codec == Codec::HEVC) return avcodec_find_decoder(AV_CODEC_ID_HEVC)!=nullptr;
#endif
#ifdef HAVE_VVDEC
    if (codec == Codec::VVC) return true;
#endif
    return false;
}

struct Decoder::State {
#ifdef HAVE_VVDEC
    vvdecDecoder* handle = nullptr;
#endif
#ifdef HAVE_HEVC
    AVCodecContext* hevc = nullptr;
    AVFrame* frame = nullptr;
    AVPacket* packet = nullptr;

    Picture decodeHEVC(const AccessUnit& au, uint64_t pts)
    {
        av_packet_unref(packet);
        if (av_new_packet(packet,int(au.bytes.size()))<0) throw std::bad_alloc();
        std::copy(au.bytes.begin(),au.bytes.end(),packet->data);
        packet->pts = packet->dts = int64_t(pts);
        if (avcodec_send_packet(hevc,packet)<0 || avcodec_receive_frame(hevc,frame)<0 ||
            frame->decode_error_flags || hevc->has_b_frames)
            throw std::runtime_error("Invalid low-delay HEVC picture");
        return convert(*frame,pts);
    }
#endif
    const Codec codec;
    uint64_t first, previous, cadence = 0;
    State(uint64_t pts, Codec c) : codec(c), first(pts), previous(pts) {}
    void open()
    {
        if (!Decoder::supports(codec)) throw std::runtime_error("Video codec unavailable");
#ifdef HAVE_HEVC
        if (codec == Codec::HEVC) {
            const auto* decoder = avcodec_find_decoder(AV_CODEC_ID_HEVC);
            hevc = avcodec_alloc_context3(decoder);
            frame = av_frame_alloc();
            packet = av_packet_alloc();
            if (!hevc || !frame || !packet) throw std::bad_alloc();
            hevc->thread_count = 1;
            hevc->max_pixels = 1024*640; // Includes coded padding.
            hevc->flags |= AV_CODEC_FLAG_LOW_DELAY;
            if (avcodec_open2(hevc,decoder,nullptr)<0)
                throw std::runtime_error("Cannot initialize HEVC");
            return;
        }
#endif
#ifdef HAVE_VVDEC
        vvdecParams params;
        vvdec_params_default(&params);
        params.threads=1;
        params.parseDelay=0;
        params.logLevel=VVDEC_SILENT;
        handle=vvdec_decoder_open(&params);
        if (!handle) throw std::runtime_error("Cannot initialize VVdeC");
#endif
    }
    ~State()
    {
#ifdef HAVE_VVDEC
        if (handle) vvdec_decoder_close(handle);
#endif
#ifdef HAVE_HEVC
        av_frame_free(&frame);
        av_packet_free(&packet);
        avcodec_free_context(&hevc);
#endif
    }
};

Decoder::Decoder() = default;
Decoder::~Decoder() = default;
void Decoder::reset() { state.reset(); }

std::vector<Picture> Decoder::decode(AccessUnit& au, uint64_t frameTicks)
{
    std::vector<Picture> out;
    const uint64_t pts=au.frame*frameTicks+au.delta;
    if (au.randomAccess) {
        reset();
        auto next=std::make_unique<State>(pts,au.codec);
        next->open();
        state=std::move(next);
    }
    if (!state) return out;
    const auto step=pts-state->previous;
    if (!au.randomAccess) {
        // DRTV 001 table A.1. Compare programme times after applying the
        // packet anchor, which may change between successive pictures.
        static constexpr uint64_t intervals[] = {11250,9000,7200,6000,3600,3000};
        if (pts <= state->previous || pts-state->first >= 180000 ||
            (state->cadence && step != state->cadence) ||
            std::find(std::begin(intervals),std::end(intervals),step) == std::end(intervals))
            throw std::runtime_error("Invalid picture timestamp");
        state->cadence=step;
    }
    state->previous=pts;
    if (state->codec != au.codec) throw std::runtime_error("Codec changed within a sequence");
    const bool last=pts-state->first+step==180000;
#ifdef HAVE_HEVC
    if (au.codec == Codec::HEVC) {
        out.push_back(state->decodeHEVC(au,pts));
        if (last) reset();
        return out;
    }
#endif
#ifdef HAVE_VVDEC
    vvdecAccessUnit input;
    vvdec_accessUnit_default(&input);
    input.payload=au.bytes.data();
    input.payloadSize=input.payloadUsedSize=int(au.bytes.size());
    input.cts=pts;
    input.ctsValid=true;

    // Drain the tail even when the file ends before the next random access
    // point. Each two-second sequence contains at most 60 pictures.
    for (int attempt=0; attempt<=60; ++attempt) {
        vvdecFrame* raw=nullptr;
        const int result=attempt ? vvdec_flush(state->handle,&raw)
                                 : vvdec_decode(state->handle,&input,&raw);
        auto release=[this](vvdecFrame* pic){ vvdec_frame_unref(state->handle,pic); };
        std::unique_ptr<vvdecFrame,decltype(release)> picture(raw,release);
        if (result!=VVDEC_OK && result!=VVDEC_TRY_AGAIN && result!=VVDEC_EOF)
            throw std::runtime_error("VVC decode failed");
        if (picture) out.push_back(convert(*picture));
        if (!last || result==VVDEC_EOF || (attempt && !picture)) break;
    }
#endif
    if (last) reset();
    return out;
}
}
