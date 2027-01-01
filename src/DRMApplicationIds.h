// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <string>

// Tentative SDC type 5 identifiers for agreed tests in DRM domain 0.
// The legacy values are receive-only. None is a public allocation.
namespace drmapp {
constexpr int Video = 0x5254; // RT
constexpr int Ginga = 0x4749; // GI
constexpr int LegacyVideo = 0xffff;
constexpr int LegacyGinga = 0x0001;

// Optional RT application data: role octet and ISO 639-3 code.
constexpr int SignedVideoRole = 1;
// Type 5 length excludes the two octets containing the header and IDs.
constexpr int VideoLength = 3;
constexpr int SignedVideoLength = VideoLength + 4;

inline bool validLanguageCode(const std::string& code)
{
    if (code.size() != 3) return false;
    for (char c : code)
        if (c < 'a' || c > 'z') return false;
    return true;
}
inline bool validSignedVideo(int app, int role, const std::string& code)
{
    return app == Video && role == SignedVideoRole && validLanguageCode(code);
}
}
