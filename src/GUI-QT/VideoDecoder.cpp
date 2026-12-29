// SPDX-License-Identifier: GPL-2.0-or-later
#include "VideoDecoder.h"
#include <vvdec/vvdec.h>
#include <algorithm>
#include <iterator>
#include <stdexcept>

namespace drmvideo {
namespace {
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
    QImage rgb(int(frame.width),int(frame.height),QImage::Format_RGB32);
    if (rgb.isNull()) throw std::bad_alloc();
    // Fixed-point Y'CbCr conversion, default to studio-range BT.601 for SD.
    const int rv=hd ? (full?403:459) : (full?359:409);
    const int gu=hd ? (full?48:55) : (full?88:100);
    const int gv=hd ? (full?120:136) : (full?183:208);
    const int bu=hd ? (full?475:541) : (full?454:516);
    auto clip=[](int v){ return std::clamp((v+128)/256,0,255); };
    for (unsigned y=0; y<frame.height; ++y) {
        auto* row=reinterpret_cast<QRgb*>(rgb.scanLine(int(y)));
        for (unsigned x=0; x<frame.width; ++x) {
            const int l=(sample(0,x,y)-(full?0:16))*(full?256:298);
            const int u=sample(1,x/2,y/2)-128, v=sample(2,x/2,y/2)-128;
            row[x]=qRgb(clip(l+rv*v),clip(l-gu*u-gv*v),clip(l+bu*u));
        }
    }
    const double aspect=double(frame.width)/frame.height*sampleAspect(vui);
    return {std::move(rgb),std::clamp(aspect,0.25,4.),frame.cts};
}
}

struct Decoder::State {
    vvdecDecoder* handle;
    uint64_t first, previous, cadence = 0;
    explicit State(uint64_t pts) : first(pts), previous(pts)
    {
        vvdecParams params;
        vvdec_params_default(&params);
        params.threads=1;
        params.parseDelay=0;
        params.logLevel=VVDEC_SILENT;
        handle=vvdec_decoder_open(&params);
        if (!handle) throw std::runtime_error("Cannot initialize VVdeC");
    }
    ~State() { vvdec_decoder_close(handle); }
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
        state=std::make_unique<State>(pts);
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
    vvdecAccessUnit input;
    vvdec_accessUnit_default(&input);
    input.payload=au.bytes.data();
    input.payloadSize=input.payloadUsedSize=int(au.bytes.size());
    input.cts=pts;
    input.ctsValid=true;

    // Drain the tail even when the file ends before the next random access
    // point. Each two-second sequence contains at most 60 pictures.
    const bool last=pts-state->first+step==180000;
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
    if (last) reset();
    return out;
}
}
