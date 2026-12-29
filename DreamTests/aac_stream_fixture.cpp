// SPDX-License-Identifier: GPL-2.0-or-later
// Generate a short AAC radio programme without any external encoder.
#include <fdk-aac/aacenc_lib.h>
#include <array>
#include <cmath>
#include <fstream>
#include <stdexcept>

static void check(AACENC_ERROR error)
{
    if (error != AACENC_OK) throw std::runtime_error("Cannot encode AAC fixture");
}

static void generate(const char* path, TRANSPORT_TYPE format, int rate)
{
    HANDLE_AACENCODER encoder = nullptr;
    check(aacEncOpen(&encoder,0,1));
    check(aacEncoder_SetParam(encoder,AACENC_AOT,AOT_AAC_LC));
    check(aacEncoder_SetParam(encoder,AACENC_CHANNELMODE,MODE_1));
    check(aacEncoder_SetParam(encoder,AACENC_SAMPLERATE,rate));
    check(aacEncoder_SetParam(encoder,AACENC_BITRATE,64000));
    check(aacEncoder_SetParam(encoder,AACENC_TRANSMUX,format));
    check(aacEncoder_SetParam(encoder,AACENC_HEADER_PERIOD,10));
    check(aacEncEncode(encoder,nullptr,nullptr,nullptr,nullptr));

    std::ofstream output(path,std::ios::binary);
    std::array<INT_PCM,1024> pcm{};
    std::array<unsigned char,8192> packet{};
    void *in = pcm.data(), *out = packet.data();
    int audio = IN_AUDIO_DATA, bytes = sizeof(pcm), sample = sizeof(INT_PCM);
    int stream = OUT_BITSTREAM_DATA, capacity = sizeof(packet), octet = 1;
    AACENC_BufDesc input{1,&in,&audio,&bytes,&sample};
    AACENC_BufDesc result{1,&out,&stream,&capacity,&octet};
    for (int i=0; i<rate*4; i+=1024) {
        for (int n=0; n<1024; ++n)
            pcm[n] = INT_PCM(12000*std::sin((i+n)*6.283185307179586*997/rate));
        AACENC_InArgs args{};
        args.numInSamples = 1024;
        AACENC_OutArgs encoded{};
        check(aacEncEncode(encoder,&input,&result,&args,&encoded));
        output.write(reinterpret_cast<char*>(packet.data()),encoded.numOutBytes);
    }
    check(aacEncClose(&encoder));
}

int main()
{
    generate("radio.aac",TT_MP4_ADTS,48000);
    generate("radio.loas",TT_MP4_LOAS,44100);
}
