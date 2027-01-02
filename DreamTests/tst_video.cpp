// SPDX-License-Identifier: GPL-2.0-or-later
#ifdef HAVE_DRTV_TX
#include <drtv/drtv.hpp>
#endif
#include "DRMApplicationIds.h"
#include "util/Vector.h"
#include "datadecoding/VideoStream.h"
#include "GUI-QT/VideoDecoder.h"
#include <zlib.h>
#include <cmath>
#include <iostream>
#include <stdexcept>

using Bytes=std::vector<uint8_t>;
using drmvideo::Stream;

static void check(bool result, const char* message)
{
    if (!result) throw std::runtime_error(message);
}

static void signalling()
{
    // DRM30 reads consecutive entities through the same bit cursor. An
    // unknown extension must leave the following service label aligned.
    for (int length = 1; length <= 127; ++length) {
        CVector<_BINARY> bits(8*(length-1)+16);
        bits.ResetBitAccess();
        if (length >= 2) bits.Enqueue(0x52,8);
        if (length >= 3) bits.Enqueue(0x54,8);
        for (int i = 3; i < length; ++i) bits.Enqueue(0xff,8);
        bits.Enqueue(0x0210,16);
        bits.ResetBitAccess();
        std::string language = "bzs";
        auto app = drmapp::readSynchronousApplication(length,true,
            [&](int width) { return bits.Separate(width); },language);
        check(length < 3 ? !app : app == 0x5254,"RT requires a complete identifier");
        check(language.empty(),"clear old sign language");
        check(bits.Separate(16) == 0x0210,"next SDC entity");
    }
}

static Bytes fragment(const Bytes& data, size_t offset, uint16_t seq, uint8_t flags)
{
    auto crc=crc32(0,data.data(),data.size());
    Bytes du{flags,1,uint8_t(seq>>8),uint8_t(seq),0,2,191,32,uint8_t(data.size()>>8),
        uint8_t(data.size()),uint8_t(offset>>8),uint8_t(offset),uint8_t(crc>>24),
        uint8_t(crc>>16),uint8_t(crc>>8),uint8_t(crc)};
    du.insert(du.end(),data.begin()+offset,data.begin()+std::min(data.size(),offset+952));
    du.resize(968);
    return du;
}

static void timing()
{
    using namespace std::chrono;
    const auto end=playout::Time{}+seconds(10);
    auto wide=playout::audioEnd(22,9000,end,3602,48000);
    check(wide.endPts==200246,"FDK delay in the PCM clock");
    check(wide.position(end-milliseconds(150))==186746,"software and device buffering");
    check(wide.position(end+seconds(1))==wide.endPts,"audio stall");
    check(wide.position(end-seconds(7))==0,"early join underflow");
    auto narrow=playout::audioEnd(5,36000,end,1920,48000);
    check(narrow.position(end)==212400,"DRM30 concealment block");
    playout::XheClock usac;
    auto advance = [&](uint64_t frame,bool modeE,unsigned count,unsigned delay,unsigned rate) {
        usac.decoded(frame,modeE,count,rate);
        return usac.queued(end,delay);
    };
    usac.reference(41,true,13184);
    auto first = advance(42,true,8192,0,48000);
    check(first && first->endPts==362280,"Mode E absolute USAC position");
    auto more = advance(44,true,12288,0,48000);
    check(more && more->endPts==first->endPts+23040,"three complete USAC units");
    check(!advance(48,true,8192,0,48000),"missing audio superframe");
    check(!advance(50,true,8192,0,48000),"wait for new reference");
    usac.reference(11,false,14592);
    auto drm30 = advance(11,false,16384,4096,48000);
    check(drm30 && drm30->endPts==396960,"DRM30 USAC and concealment delay");
    // 16384 decoded samples alone cannot fill one DRM30 output block.
    // The following 20480 leave 17664 waiting after a 19200-sample write.
    usac.decoded(12,false,20480,48000);
    auto queued = usac.queued(end,4096+17664);
    check(queued && queued->endPts==drm30->endPts+5280,"pending PCM in DRM30 ring");
    check(!advance(13,false,0,4096,48000),"bad superframe");
    usac.reference(1,true,16768);
    check(!advance(2,true,8192,0,48000),"late tune before local epoch");
    check(bool(advance(4,true,8192,0,48000)),"late tune recovery");
    check(!advance(6,true,8192,0,44100),"unsupported sample rate");
    // A device clock 100 ppm slower than the nominal sample rate.
    const auto later=playout::audioEnd(36022,9000,end+milliseconds(3600360),3602,48000);
    check(later.position(end+seconds(3600))==wide.endPts+324000000-32400,
          "refreshing the audio reference must track drift");
}

static void packed()
{
    for (uint8_t flags : {0x2b,0x23}) {
        Stream s;
        const auto codec=flags==0x2b ? drmvideo::Codec::HEVC : drmvideo::Codec::VVC;
        Bytes data;
        for (int i=0; i<20; ++i) data.insert(data.end(),{0,100});
        data.resize(2040,42);
        for (unsigned i=0; i<5; ++i) s.push(Bytes(968),i);
        s.push(fragment(data,0,20,flags),1);
        s.push(fragment(data,1904,20,flags),2);
        check(s.take(2).units.empty(),"missing compact fragment");
        auto send=[&](uint16_t count) {
            for (size_t offset=0; offset<data.size(); offset+=952)
                s.push(fragment(data,offset,count,flags),5+offset/952);
        };
        auto marked = [&](size_t offset,unsigned lag) {
            auto f = fragment(data,offset,20,flags|0x40);
            for (unsigned i=0;i<4;++i) f[4+i]=uint8_t(lag>>(24-i*8));
            return f;
        };
        check(s.push(marked(0,96001),1)==Stream::Invalid && !s.xheLag(),"invalid lag");
        check(s.push(marked(0,13184),1)==Stream::Pending && s.xheLag()==13184,"USAC lag");
        check(s.push(marked(952,13185),2)==Stream::Invalid && !s.xheLag(),"lag changed");
        for (size_t offset=0;offset<data.size();offset+=952)
            s.push(marked(offset,13184),1+offset/952);
        auto timed=s.take(3);
        check(timed.units.size()==20 && timed.units.front().delta==180000 &&
              timed.units.front().codec==codec && !s.xheLag(),"marked presentation delay");
        s.reset();
        send(21);
        data[1]=0;
        send(20);
        data[1]=101;
        send(20);
        check(s.take(7).units.empty(),"invalid compact directory");
        data[1]=100;
        send(20);
        auto batch=s.take(7);
        check(batch.units.size()==20 && s.bitrateKbps(false)==8. &&
              s.frameRate(false)==10.,"compact metrics exclude directory");
        for (unsigned i=0; i<20; ++i) {
            auto& au=batch.units[i];
            check(au.frame==5 && au.delta==180000+9000*i && au.randomAccess==(!i) &&
                  au.bytes==Bytes(100,42) && au.codec==codec,"compact picture timing");
        }
        for (int i=0; i<10; ++i) s.push(Bytes(968),8+i);
        check(s.bitrateKbps(false)==0.,"expire compact rate");
        // Two omitted positions still leave the original 10 fps cadence.
        data.resize(1840);
        data[37]=data[39]=0;
        auto corrupt=fragment(data,952,20,flags);
        corrupt[22]^=1;
        s.push(fragment(data,0,20,flags),5);
        s.push(corrupt,6);
        check(s.take(6).units.empty(),"reject corrupted shortened payload");
        std::swap(data[35],data[39]);
        send(20);
        check(s.take(7).units.empty(),"reject interior hole with valid CRC");
        std::swap(data[35],data[39]);
        send(20);
        batch=s.take(7);
        if (flags==0x2b) {
            check(batch.units.size()==18 && batch.units.back().delta==180000+17*9000 &&
                  s.bitrateKbps(false)==7.2 && s.frameRate(false)==10.,
                  "HEVC prefix preserves timing and payload rate");
        } else check(batch.units.empty(),"VVC requires all pictures");
    }
}

static void intervalCapacity()
{
    // At 968 bytes per field each logical frame can carry 952 payload bytes.
    for (bool modeE : {false,true}) {
        Stream stream;
        const unsigned fields = modeE ? 20 : 5;
        Bytes data(952*fields+1, 0);
        auto setLength = [&] {
            // One complete HEVC AU followed by 19 held positions.
            data[0] = uint8_t((data.size()-40)>>8);
            data[1] = uint8_t(data.size()-40);
        };
        setLength();
        check(stream.push(fragment(data,0,20,0x2b),0,modeE)==Stream::Invalid,
              "reject a sequence one byte over the two-second budget immediately");
        data.pop_back();
        setLength();
        for (unsigned j=0; j<fields; ++j) {
            const auto status=stream.push(fragment(data,952*j,20,0x2b),fields+j,modeE);
            check(status==(j+1==fields ? Stream::Complete : Stream::Pending),
                  "accept all available fields, including optional transmitter guards");
        }
        check(stream.take(2*fields-1).units.size()==1,"recovery at exact capacity");
    }
}

static void transport()
{
    Stream stream;
    Bytes data;
    for (int i=0; i<20; ++i) data.insert(data.end(),{0,70});
    data.resize(1440,42);
    auto first=fragment(data,0,20,0x2b), last=fragment(data,952,20,0x2b);
    check(stream.push(Bytes(4096),0)==Stream::Invalid,"oversized field");
    check(stream.push(Bytes(16),0)==Stream::Invalid,"empty payload");
    check(stream.push(last,0)==Stream::Invalid,"join in the middle");
    check(stream.push(first,1)==Stream::Pending,"partial interval");
    check(stream.push(last,3)==Stream::Invalid,"logical frame gap");
    stream.push(first,4);
    check(stream.push(Bytes(968),5)==Stream::Invalid,"fill during reassembly");
    stream.push(first,6);
    last.back()=1;
    check(stream.push(last,7)==Stream::Invalid,"nonzero padding");
    last.back()=0;
    stream.push(first,8);
    last[1]++;
    check(stream.push(last,9)==Stream::Invalid,"wrong epoch");
    last[1]--;
    auto wrongLength=last;
    wrongLength.pop_back();
    stream.push(first,8);
    check(stream.push(wrongLength,9)==Stream::Invalid,"unexpected field size");
    check(stream.take(9).units.empty(),"never deliver damaged pictures");
    for (unsigned i=0; i<4; ++i) {
        stream.push(first,10+5*i);
        check(stream.push(last,11+5*i)==Stream::Complete,"rejoin after loss");
    }
    const auto batch=stream.take(26);
    check(batch.generation && batch.units.size()==20 && batch.units.front().frame==25 &&
          batch.units.front().randomAccess,"overrun retains one decodable interval");
    stream.reset();
    check(!stream.bitrateKbps(false) && !stream.frameRate(false),"clear metrics");
}

#ifdef HAVE_DRTV_TX
static void roundtrip(bool sd)
{
    for (auto codec : {drmvideo::Codec::HEVC,drmvideo::Codec::VVC}) {
        const bool hevc=codec==drmvideo::Codec::HEVC;
        if (!drmvideo::Decoder::supports(codec) || (hevc && !drtv::hevc_available())) continue;
        for (unsigned bytes : {2092u,1488u,1399u}) {
            const bool wide=bytes==1399;
            if (sd && wide) continue;
            const bool pal=bytes==2092;
            drtv::Profile p{wide ? 9000u : 36000u,0,wide ? 2u : 0u,
                            hevc ? drtv::Format::hevc : drtv::Format::vvc,bytes};
            drtv::Video v{160,120,25,40,2};
            if (sd) v={720,pal ? 576u : 480u,pal ? 50u : 60u,40,4,
                       pal ? drtv::SampleAspect{16,15} : drtv::SampleAspect{32,27}};
            Bytes source(v.input_bytes(),128);
            auto result=drtv::Encoder(p,v).encode(source.data(),source.size());
            drtv::Mux mux(p);
            check(mux.submit(0,result.units)==drtv::Admission::accepted,"compact admission");
            Stream stream;
            for (unsigned i=0; i<p.frames(); ++i)
                check(stream.push(mux.next().packets,i,wide)!=Stream::Invalid,"synchronous reassembly");
            auto batch=stream.take(p.frames());
            drmvideo::Decoder decoder;
            unsigned count=0;
            for (auto& au : batch.units) {
                for (const auto& pic : decoder.decode(au,p.frame_ticks)) {
                    check(pic.image.size()==QSize(v.width,v.height),"raster");
                    check(std::abs(pic.displayAspect-double(v.width)*v.sar.width/v.height/v.sar.height)<1e-6,
                          "display aspect");
                    check(pic.pts==180000u+count*(180000u/v.pictures),"presentation cadence");
                    ++count;
                }
            }
            check(count==v.pictures,"decoded picture count");
            std::cout << (hevc ? "HEVC " : "VVC ") << bytes << " bytes/frame, " << count << " pictures\n";
        }
    }
}
#endif

int main(int argc,char** argv)
{
    signalling();
    timing();
    transport();
    intervalCapacity();
    packed();
#ifdef HAVE_DRTV_TX
    roundtrip(argc==2 && std::string(argv[1])=="--sd");
#endif
}
