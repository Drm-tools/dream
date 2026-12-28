/******************************************************************************\
 *
 * Copyright (c) 2013
 *
 * Author(s):
 *  David Flamand
 *
 * Description:
 *  See aac_codec.cpp
 *
 ******************************************************************************
 *
 * This program is free software; you can redistribute it and/or modify it under
 * the terms of the GNU General Public License as published by the Free Software
 * Foundation; either version 2 of the License, or (at your option) any later
 * version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
 * FOR A PARTICULAR PURPOSE. See the GNU General Public License for more
 * details.
 *
 * You should have received a copy of the GNU General Public License along with
 * this program; if not, write to the Free Software Foundation, Inc.,
 * 59 Temple Place, Suite 330, Boston, MA 02111-1307 USA
 *
\******************************************************************************/

#ifndef AAC_CODEC_H_
#define AAC_CODEC_H_

#include "AudioCodec.h"
#ifdef USE_FAAC3
# include <faac.h>
# include <faad3.h>
# if !defined(FAAC_HAS_DRM) || !defined(FAAD_HAS_DRM)
#  error "ENABLE_FAAC3 requires DRM-enabled FAAC and FAAD3 headers"
# endif
#else
#ifdef USE_FAAD2_LIBRARY
# include <neaacdec.h>
#else
# include "neaacdec_dll.h"
#endif
#ifdef USE_FAAC_LIBRARY
# include <faac.h>
#else
# include "faac_dll.h"
#endif
#endif

class AacCodec : public CAudioCodec
{
public:
	AacCodec();
	virtual ~AacCodec();
	/* Decoder */
	virtual std::string DecGetVersion();
	virtual bool CanDecode(CAudioParam::EAudCod eAudioCoding);
    virtual bool DecOpen(const CAudioParam& AudioParam, int& iAudioSampleRate);
    virtual EDecError Decode(const std::vector<uint8_t>& audio_frame, uint8_t aac_crc_bits, CVector<_REAL>& left,  CVector<_REAL>& right);
    virtual void DecClose();
	virtual void DecUpdate(CAudioParam& AudioParam);
    /* Encoder */
	virtual std::string EncGetVersion();
	virtual bool CanEncode(CAudioParam::EAudCod eAudioCoding);
    virtual bool EncOpen(const CAudioParam& AudioParam, unsigned long& lNumSampEncIn, unsigned long& lMaxBytesEncOut);
    virtual int Encode(CVector<_SAMPLE>& vecsEncInData, unsigned long lNumSampEncIn, CVector<uint8_t>& vecsEncOutData, unsigned long lMaxBytesEncOut);
#ifdef USE_FAAC3
    int EncGetBitrate() const override { return encoder ? int(params.bit_rate) : 0; }
    int EncPadFrame(CVector<uint8_t>& frame, int bytes, int target) override;
#endif
    virtual void EncClose();
	virtual void EncSetBitrate(int iBitRate);
	virtual void EncUpdate(CAudioParam& AudioParam);
protected:
    std::string fileName(const CParameter& Parameters) const override;
#ifdef USE_FAAC3
    faad_decoder* decoder = nullptr;
    faac_encoder* encoder = nullptr;
    faac_params params{};
    int lookaheadFrames = 0;
    int bufferSilence(const faac_encoder_info& info, int limit);
    std::vector<int16_t> pcm;
    std::vector<uint8_t> packet;
#else
	NeAACDecHandle hFaadDecoder;
	faacEncHandle hFaacEncoder;
    int iEncChannels = 1;
#endif
};

#endif // AAC_CODEC_H_
