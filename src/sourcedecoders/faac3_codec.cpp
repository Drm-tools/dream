// SPDX-License-Identifier: GPL-2.0-or-later
// Native DRM AAC in FAAC and FAAD3. Dream owns the audio superframe.
#include "aac_codec.h"
#include <algorithm>
#include <iostream>

AacCodec::AacCodec() = default;

AacCodec::~AacCodec()
{
    DecClose();
    EncClose();
}

std::string AacCodec::DecGetVersion()
{
    faad_library_info info{};
    info.struct_size = sizeof(info);
    return faad_get_library_info(&info) == FAAD_OK ? std::string("FAAD3 ") + info.version : "FAAD3";
}

bool AacCodec::CanDecode(CAudioParam::EAudCod coding)
{
    faad_library_info info{};
    info.struct_size = sizeof(info);
    return coding == CAudioParam::AC_AAC && faad_get_library_info(&info) == FAAD_OK &&
           (info.flags & FAAD_LIB_DRM);
}

bool AacCodec::DecOpen(const CAudioParam& ap, int& rate)
{
    DecClose();
    rate = 0;
    faad_config cfg;
    faad_config_init(&cfg, sizeof(cfg));
    cfg.stream_format = FAAD_STREAM_DRM;
    cfg.output_format = FAAD_OUTPUT_16BIT;
    const auto sdc = ap.getType9Bytes();
    if (sdc.size() < 2 || faad_decoder_open(&cfg, sdc.data(), 2, &decoder) != FAAD_OK)
        return false;
    faad_stream_info info{};
    info.struct_size = sizeof(info);
    if (faad_decoder_get_info(decoder, &info) != FAAD_OK) {
        DecClose();
        return false;
    }
    pcm.resize(info.max_output_bytes / sizeof(int16_t));
    rate = int(info.sample_rate);
    return true;
}

CAudioCodec::EDecError AacCodec::Decode(const std::vector<uint8_t>& frame, uint8_t crc,
                                        CVector<_REAL>& left, CVector<_REAL>& right)
{
    if (!decoder || frame.empty() || frame.size() >= 4096)
        return DECODER_ERROR_UNKNOWN;
    writeFile(frame);
    packet.resize(frame.size() + 1);
    packet[0] = crc;
    std::copy(frame.begin(), frame.end(), packet.begin() + 1);
    uint32_t used, bytes, flags;
    if (faad_decode_frame(decoder, packet.data(), uint32_t(packet.size()), &used,
                          pcm.data(), uint32_t(pcm.size() * sizeof(int16_t)), &bytes, &flags) != FAAD_OK ||
        used != packet.size() || (flags & FAAD_FRAME_CONCEALED))
        return DECODER_ERROR_CORRUPTED;
    faad_stream_info info{};
    info.struct_size = sizeof(info);
    if (faad_decoder_get_info(decoder, &info) != FAAD_OK || info.channels < 1 || info.channels > 2 ||
        !info.frame_samples || bytes != info.frame_samples * info.channels * sizeof(int16_t))
        return DECODER_ERROR_UNKNOWN;
    const int n = int(info.frame_samples);
    if (left.Size() != n) left.Init(n);
    if (right.Size() != n) right.Init(n);
    for (int i = 0; i < n; ++i) {
        left[i] = pcm[i * info.channels];
        right[i] = pcm[i * info.channels + info.channels - 1];
    }
    return DECODER_ERROR_OK;
}

void AacCodec::DecClose()
{
    if (decoder) faad_decoder_close(&decoder);
}

void AacCodec::DecUpdate(CAudioParam&) {}

std::string AacCodec::EncGetVersion()
{
    faac_library_info info{};
    info.struct_size = sizeof(info);
    return faac_get_library_info(&info) == FAAC_OK ? std::string("FAAC ") + info.version : "FAAC";
}

bool AacCodec::CanEncode(CAudioParam::EAudCod coding)
{
    faac_library_info info{};
    info.struct_size = sizeof(info);
    return coding == CAudioParam::AC_AAC && faac_get_library_info(&info) == FAAC_OK &&
           (info.flags & FAAC_LIB_DRM);
}

void AacCodec::EncUpdate(CAudioParam& ap)
{
    ap.eSBRFlag = CAudioParam::SB_NOT_USED;
    if (ap.eAudioMode == CAudioParam::AM_P_STEREO)
        ap.eAudioMode = CAudioParam::AM_STEREO;
}

bool AacCodec::EncOpen(const CAudioParam& ap, unsigned long& samples, unsigned long& capacity)
{
    EncClose();
    samples = capacity = 0;
    if (ap.eAudioCoding != CAudioParam::AC_AAC || ap.eSBRFlag != CAudioParam::SB_NOT_USED ||
        (ap.eAudioMode != CAudioParam::AM_MONO && ap.eAudioMode != CAudioParam::AM_STEREO) ||
        (ap.eAudioSamplRate != CAudioParam::AS_12KHZ && ap.eAudioSamplRate != CAudioParam::AS_24KHZ))
        return false;
    faac_params_init(&params, sizeof(params));
    params.stream_format = FAAC_STREAM_DRM;
    params.sample_rate = ap.eAudioSamplRate == CAudioParam::AS_12KHZ ? 12000 : 24000;
    params.channels = ap.eAudioMode == CAudioParam::AM_MONO ? 1 : 2;
    params.input_format = FAAC_INPUT_16BIT;
    params.flags = FAAC_FLAG_TNS;
    params.bit_rate = 24000;
    if (faac_encoder_open(&params, &encoder) != FAAC_OK) return false;
    faac_encoder_info info{};
    info.struct_size = sizeof(info);
    if (faac_encoder_get_info(encoder, &info) != FAAC_OK) {
        EncClose();
        return false;
    }
    samples = info.frame_samples * params.channels;
    capacity = info.max_output_bytes;
    return true;
}

void AacCodec::EncSetBitrate(int rate)
{
    if (!encoder) return;
    EncClose();
    if (rate <= 0) return;
    // Dream budgets payload bytes separately from the per-frame CRC byte.
    params.peak_bit_rate = uint32_t(rate) + params.sample_rate * 8 / 960;
    params.bit_rate = uint32_t(rate);
    if (faac_encoder_open(&params, &encoder) != FAAC_OK)
        std::cerr << "FAAC could not configure DRM AAC at " << rate << " bit/s" << std::endl;
}

int AacCodec::Encode(CVector<_SAMPLE>& in, unsigned long samples,
                     CVector<uint8_t>& out, unsigned long capacity)
{
    static_assert(sizeof(_SAMPLE) == sizeof(int16_t), "FAAC expects 16-bit PCM");
    uint32_t bytes;
    if (!encoder || samples > in.size() || capacity > out.size() ||
        faac_encoder_encode(encoder, in.data(), uint32_t(samples), out.data(),
                            uint32_t(capacity), &bytes) != FAAC_OK)
        return -1;
    return int(bytes);
}

void AacCodec::EncClose()
{
    if (encoder) faac_encoder_close(&encoder);
}
