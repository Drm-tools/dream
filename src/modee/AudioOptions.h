// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "../SDC/audioparam.h"

namespace modee {
enum class Profile { Auto, AAC48, AAC24, HE, HEv2, XHE };
struct AudioOptions {
    Profile codec = Profile::Auto;
    int channels = 2;
    int kbps = 0; // zero selects automatic rate
    int loudness = CAudioParam::XHE_DEFAULT_LUFS;

    Profile resolved(bool qam16) const
    {
        return codec == Profile::Auto ? (qam16 ? Profile::AAC48 : Profile::HE) : codec;
    }

    // The encoder and the codec dialog must see the same effective profile.
    CAudioParam parameters(bool qam16) const
    {
        const auto profile = resolved(qam16);
        const bool ps = profile == Profile::HEv2;
        const bool sbr = ps || profile == Profile::HE;
        CAudioParam ap;
        ap.eAudioCoding = profile == Profile::XHE ? CAudioParam::AC_xHE_AAC : CAudioParam::AC_AAC;
        ap.eAudioMode = ps ? CAudioParam::AM_P_STEREO :
            channels == 1 ? CAudioParam::AM_MONO : CAudioParam::AM_STEREO;
        ap.eAudioSamplRate = sbr || profile == Profile::AAC24 ? CAudioParam::AS_24KHZ : CAudioParam::AS_48KHZ;
        ap.eSBRFlag = sbr ? CAudioParam::SB_USED : CAudioParam::SB_NOT_USED;
        ap.iXheLoudness = loudness;
        return ap;
    }

    void setAAC(const CAudioParam& ap, bool qam16)
    {
        channels = ap.eAudioMode == CAudioParam::AM_MONO ? 1 : 2;
        const auto profile = ap.eAudioMode == CAudioParam::AM_P_STEREO ? Profile::HEv2 :
            ap.eSBRFlag == CAudioParam::SB_USED ? Profile::HE :
            ap.eAudioSamplRate == CAudioParam::AS_48KHZ ? Profile::AAC48 : Profile::AAC24;
        // A channel-only edit must leave Automatic tracking the constellation.
        if (profile != resolved(qam16)) codec = profile;
    }
};
}
