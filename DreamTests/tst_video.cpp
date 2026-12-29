// SPDX-License-Identifier: GPL-2.0-or-later
#ifdef HAVE_DRTV_TX
#include <drtv/drtv.hpp>
#include <QTemporaryDir>
#endif
#include "datadecoding/VideoStream.h"
#include "GUI-QT/VideoDecoder.h"
#include <zlib.h>
#include <cmath>
#include <fstream>
#include <iostream>
#include <stdexcept>

using Bytes=std::vector<uint8_t>;
using drmvideo::Stream;

static void check(bool result, const char* message)
{
    if (!result) throw std::runtime_error(message);
}

static Bytes fragment(const Bytes& data, size_t offset, uint16_t seq=0, uint8_t flags=0x13)
{
    auto crc=crc32(0,data.data(),data.size());
    Bytes du{flags,1,uint8_t(seq>>8),uint8_t(seq),0,2,191,32,uint8_t(data.size()>>8),
        uint8_t(data.size()),uint8_t(offset>>8),uint8_t(offset),uint8_t(crc>>24),
        uint8_t(crc>>16),uint8_t(crc>>8),uint8_t(crc)};
    du.insert(du.end(),data.begin()+offset,data.begin()+std::min(data.size(),offset+952));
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
    // A device clock 100 ppm slower than the nominal sample rate.
    const auto later=playout::audioEnd(36022,9000,end+milliseconds(3600360),3602,48000);
    check(later.position(end+seconds(3600))==wide.endPts+324000000-32400,
          "refreshing the audio reference must track drift");
}

static void bitrate()
{
    for (bool modeE : {false,true}) {
        Stream stream;
        const int frames = modeE ? 20 : 5;
        Bytes picture(1400,42);
        stream.beginFrame();
        stream.push(fragment(picture,0),1);
        stream.beginFrame();
        stream.push(fragment(picture,952),1);
        stream.push(fragment(Bytes(100,7),0),2);
        stream.take(2);
        auto corrupt = fragment(Bytes(500,3),0);
        corrupt.back() ^= 1;
        stream.push(corrupt,2);
        for (int i=2; i<frames; ++i) {
            check(!stream.bitrateKbps(modeE),"incomplete bitrate window");
            stream.beginFrame();
            stream.push({0},i+1);
        }
        check(stream.bitrateKbps(modeE)==6.0,"count only valid video payload, even after take");
        stream.beginFrame();
        check(stream.bitrateKbps(modeE)==6.0,"count a fragmented picture at completion");
        stream.beginFrame();
        check(stream.bitrateKbps(modeE)==0.0,"idle frames must age out old pictures");
        stream.reset();
        check(!stream.bitrateKbps(modeE),"clear bitrate on service change");
        stream.push(fragment({7},0),1);
        auto second=fragment({8},0,1,16);
        const unsigned delta=180000+7200-(modeE ? 9000 : 36000);
        for (int j=0;j<4;++j) second[4+j]=uint8_t(delta>>(24-8*j));
        stream.push(second,2);
        check(stream.frameRate(modeE)==12.5,"presentation cadence across logical frames");
        stream.lost();
        check(!stream.frameRate(modeE),"discard cadence across a lost picture");
    }
}

static void packed()
{
    for (uint8_t flags : {0x2b,0x23}) {
        Stream s;
        const auto codec=flags==0x2b ? drmvideo::Codec::HEVC : drmvideo::Codec::VVC;
        Bytes data;
        for (int i=0; i<20; ++i) data.insert(data.end(),{0,100});
        data.resize(2040,42);
        for (unsigned i=0; i<5; ++i) s.beginFrame();
        s.push(fragment(data,0,20,flags),1);
        s.push(fragment(data,1904,20,flags),2);
        check(s.take(2).units.empty(),"missing compact fragment");
        auto send=[&](uint16_t count) {
            for (size_t offset=0; offset<data.size(); offset+=952)
                s.push(fragment(data,offset,count,flags),5+offset/952);
        };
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
        for (int i=0; i<10; ++i) s.beginFrame();
        check(s.bitrateKbps(false)==0.,"expire compact rate");
        // Two omitted positions still leave the original 10 fps cadence.
        data.resize(1840);
        data[37]=data[39]=0;
        auto corrupt=fragment(data,952,20,flags);
        corrupt.back()^=1;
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

static void transport()
{
    Stream stream;
    Bytes data(1400,42);
    auto first=fragment(data,0), last=fragment(data,952);
    stream.push(last,0);
    stream.push(first,1);
    check(stream.take(1).units.empty(),"partial AU");
    stream.push(last,2);
    auto batch=stream.take(2);
    check(batch.units.size()==1 && batch.units[0].frame==1 &&
          batch.units[0].delta==180000 && batch.units[0].bytes==data,"first packet anchor");
    stream.push(fragment({7},0,1,16),2);
    stream.push(fragment({8},0,3,16),3);
    stream.push(fragment({9},0,4,16),3);
    check(stream.take(3).units.size()==1,"loss must stop prediction");
    stream.push(first,4);
    last.back()^=1;
    stream.push(last,5);
    check(stream.take(5).units.empty(),"CRC32");
    stream.push(first,6);
    stream.lost();
    stream.push(fragment(data,952),7);
    check(stream.take(7).units.empty(),"interrupted AU");
    stream.push(fragment({1},0,0,0x17),8);
    check(stream.take(8).unsupported,"AV2 must not reach VVdeC");
    for (int i=0; i<76; ++i) stream.push(fragment({42},0),9+i);
    batch=stream.take(85);
    check(batch.generation && batch.units.size()==1 && batch.units.front().bytes==Bytes{42},
          "overrun must retain complete RAP");
    for (int i=0; i<76; ++i)
        stream.push(fragment({42},0,i,i%30==0 ? 0x12 : 0x10),i);
    batch=stream.take(76);
    check(batch.units.size()==16 && batch.units.front().randomAccess &&
          batch.units.front().frame==60 && batch.units.back().frame==75,
          "overrun must preserve the latest decodable sequence");
}

// Drive the native video stages with the same demodulated captures as DRTV.
// The outer packet CRC and service signalling are covered by Dream's receiver.
static void capture(const std::string& path, int slotsPerFrame, uint64_t ticks, int expected,
                    int height=0, double aspect=0.)
{
    std::ifstream input(path,std::ios::binary);
    check(bool(input),"missing capture");
    Stream stream;
    drmvideo::Decoder decoder;
    Bytes packet(124),du;
    int count=0, slot=0;
    uint64_t start=0, prev=0;
    while (count<expected && input.read(reinterpret_cast<char*>(packet.data()),124)) {
        uint64_t frame=slot++/slotsPerFrame;
        if (packet[0]&0x30) continue;
        if (packet[0]&128) { start=frame; du.clear(); }
        const int offset=packet[0]&8 ? 2 : 1;
        const int n=offset==2 ? packet[1] : 121;
        check(n<=122-offset,"padding");
        du.insert(du.end(),packet.begin()+offset,packet.begin()+offset+n);
        if (!(packet[0]&64)) continue;
        stream.push(du,start);
        auto batch=stream.take(frame);
        for (auto& au : batch.units) {
            for (const auto& pic : decoder.decode(au,ticks)) {
                check(!pic.image.isNull(),"null picture");
                if (height) {
                    check(pic.image.size()==QSize(720,height),"SD raster");
                    check(std::abs(pic.displayAspect-aspect)<1e-6,"SD display aspect");
                    check(pic.pts==180000u+uint64_t(count)*(180000u/expected),"SD picture cadence");
                } else if (count) check(pic.pts>prev && pic.pts-prev<=11250,"picture timing");
                prev=pic.pts;
                ++count;
            }
        }
    }
    std::cout << path << " decoded " << count << " pictures\n";
    check(count==expected,"missing decoded pictures");
}

#ifdef HAVE_DRTV_TX
static void roundtrip()
{
    QTemporaryDir tmp;
    check(tmp.isValid(),"temporary file");
    auto path=tmp.filePath("sequence.pkt").toStdString();
    for (auto codec : {drmvideo::Codec::HEVC,drmvideo::Codec::VVC}) {
        const bool hevc=codec==drmvideo::Codec::HEVC;
        if (!drmvideo::Decoder::supports(codec) || (hevc && !drtv::hevc_available())) continue;
        drtv::Profile p{36000,16,0,hevc ? drtv::Format::hevc : drtv::Format::vvc};
        drtv::Video v{160,120,25,40,2};
        Bytes source(v.input_bytes(),128);
        auto result=drtv::Encoder(p,v).encode(source.data(),source.size());
        drtv::Mux mux(p);
        check(mux.submit(0,result.units)==drtv::Admission::accepted,"compact admission");
        std::ofstream out(path,std::ios::binary);
        for (unsigned i=0; i<p.frames(); ++i) {
            const auto frame=mux.next();
            out.write(reinterpret_cast<const char*>(frame.packets.data()),frame.packets.size());
        }
        out.close();
        capture(path,16,36000,25);
    }
}
#endif

int main(int argc,char** argv)
{
    timing();
    bitrate();
    transport();
    packed();
#ifdef HAVE_DRTV_TX
    if (argc==1) roundtrip();
#endif
    if (argc==6 && std::string(argv[1])=="--packets") {
        capture(argv[2],std::stoi(argv[3]),std::stoi(argv[4]),std::stoi(argv[5]));
    } else if (argc==3 && std::string(argv[2])=="--sd") {
        const std::string dir=argv[1];
        capture(dir+"/sd-720x576-25.pkt",10,9000,50,576,4./3);
        capture(dir+"/sd-720x480-30.pkt",10,9000,60,480,16./9);
    } else if (argc==2) {
        const std::string dir=argv[1];
        capture(dir+"/airspy-a.pkt",16,36000,40);
        capture(dir+"/file-b.pkt",12,36000,40);
        capture(dir+"/formats.pkt",10,9000,300);
    }
}
