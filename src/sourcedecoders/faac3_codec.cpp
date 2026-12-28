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
    faac_library_info info{};
    info.struct_size = sizeof(info);
    if (faac_get_library_info(&info) != FAAC_OK) return;

    if (info.max_channels == 1)
        ap.eAudioMode = CAudioParam::AM_MONO;
    if (ap.eAudioMode == CAudioParam::AM_P_STEREO) {
        ap.eSBRFlag = CAudioParam::SB_USED;
        if (!(info.flags & FAAC_LIB_PS)) {
            ap.eAudioMode = CAudioParam::AM_STEREO;
            ap.eAudioSamplRate = CAudioParam::AS_24KHZ;
            std::cerr << "FAAC built without PS, using regular stereo" << std::endl;
        }
    }
    if (!(info.flags & FAAC_LIB_SBR))
        ap.eSBRFlag = CAudioParam::SB_NOT_USED;
}

bool AacCodec::EncOpen(const CAudioParam& ap, unsigned long& samples, unsigned long& capacity)
{
    EncClose();
    samples = capacity = 0;
    const bool ps = ap.eAudioMode == CAudioParam::AM_P_STEREO;
    const bool sbr = ap.eSBRFlag == CAudioParam::SB_USED;
    if (ap.eAudioCoding != CAudioParam::AC_AAC || (ps && !sbr) ||
        (!ps && ap.eAudioMode != CAudioParam::AM_MONO && ap.eAudioMode != CAudioParam::AM_STEREO) ||
        (ap.eAudioSamplRate != CAudioParam::AS_12KHZ && ap.eAudioSamplRate != CAudioParam::AS_24KHZ &&
         (ap.eAudioSamplRate != CAudioParam::AS_48KHZ || sbr)))
        return false;
    faac_params_init(&params, sizeof(params));
    params.stream_format = FAAC_STREAM_DRM;
    params.object_type = ps ? FAAC_OBJ_HE_AAC_V2 : sbr ? FAAC_OBJ_HE_AAC_V1 : FAAC_OBJ_LC;
    const unsigned coreRate = ap.eAudioSamplRate == CAudioParam::AS_48KHZ ? 48000 :
                              ap.eAudioSamplRate == CAudioParam::AS_12KHZ ? 12000 : 24000;
    params.sample_rate = sbr ? 2 * coreRate : coreRate;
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
    // Measure input buffering with the sizing encoder. encoder_delay
    // describes PCM alignment, not the number of empty encode calls.
    // Even the shortest AAC superframe contains five frames, both
    // at 12 kHz in Modes A-D and at 24 kHz in Mode E.
    constexpr int limit = 5;
    lookaheadFrames = bufferSilence(info, limit);
    if (lookaheadFrames < 0 || lookaheadFrames == limit) {
        EncClose();
        return false;
    }
    samples = info.frame_samples * params.channels;
    capacity = info.max_output_bytes;
    return true;
}

// Return the number of empty encode calls before the first packet or limit.
int AacCodec::bufferSilence(const faac_encoder_info& info, int limit)
{
    const unsigned count = info.frame_samples * params.channels;
    std::vector<int16_t> silence(count);
    std::vector<uint8_t> scratch(info.max_output_bytes);
    for (int i = 0; i < limit; ++i) {
        uint32_t bytes = 0;
        if (faac_encoder_encode(encoder, silence.data(), count, scratch.data(),
                                info.max_output_bytes, &bytes) != FAAC_OK)
            return -1;
        if (bytes) return i;
    }
    return limit;
}

void AacCodec::EncSetBitrate(int rate)
{
    if (!encoder) return;
    EncClose();
    if (rate <= 0) return;
    // Dream reserves the core CRC separately. The SBR CRC is part of the payload.
    const unsigned frameSamples = params.object_type == FAAC_OBJ_LC ? 960 : 1920;
    params.peak_bit_rate = uint32_t(rate) + params.sample_rate * 8 / frameSamples;
    params.bit_rate = uint32_t(rate);
    if (faac_encoder_open(&params, &encoder) != FAAC_OK) {
        std::cerr << "FAAC could not configure DRM AAC at " << rate << " bit/s" << std::endl;
        return;
    }
    // Replay only the empty calls. The first packet can carry the SBR
    // header and must be sent in the first superframe.
    faac_encoder_info info{};
    info.struct_size = sizeof(info);
    if (faac_encoder_get_info(encoder, &info) != FAAC_OK ||
        bufferSilence(info, lookaheadFrames) != lookaheadFrames) {
        std::cerr << "FAAC could not prime the DRM AAC encoder" << std::endl;
        EncClose();
        return;
    }
    std::cerr << "FAAC DRM AAC at " << rate << " bit/s" << std::endl;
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

int AacCodec::EncPadFrame(CVector<uint8_t>& frame, int bytes, int target)
{
    if (!encoder || bytes <= 1 || target <= bytes || size_t(target) > frame.size())
        return bytes;

    faac_encoder_info info{};
    info.struct_size = sizeof(info);
    if (faac_encoder_get_info(encoder, &info) != FAAC_OK ||
        info.drm_sbr_bits > unsigned(bytes - 1) * 8)
        return bytes;

    // The core grows forwards and the SBR extension backwards. The boundary
    // byte can contain both, with the low bits belonging to the extension.
    const int whole = int(info.drm_sbr_bits / 8);
    const int rem = int(info.drm_sbr_bits % 8);
    std::copy_backward(frame.begin() + bytes - whole, frame.begin() + bytes, frame.begin() + target);
    std::fill(frame.begin() + bytes - whole, frame.begin() + target - whole, 0);
    if (rem) {
        const uint8_t mask = uint8_t((1u << rem) - 1);
        auto& boundary = frame[bytes - whole - 1];
        frame[target - whole - 1] = boundary & mask;
        boundary &= uint8_t(~mask);
    }
    return target;
}

void AacCodec::EncClose()
{
    if (encoder) faac_encoder_close(&encoder);
}
