// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <optional>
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

// Read the application data after the stream-mode flags. Only RT defines
// an extension. Its validity affects the label, never the video identifier.
// Consume unknown lengths too, so the next SDC entity remains aligned.
template<class ReadBits>
std::optional<int> readSynchronousApplication(int length, bool drmDomain,
                                              ReadBits read, std::string& language)
{
    language.clear();
    if (length < VideoLength) {
        if (length == 2) read(8);
        return std::nullopt;
    }
    const int app = read(16);
    if (length == VideoLength) return app;

    const bool video = drmDomain && app == Video;
    if (video && length == SignedVideoLength) {
        const int role = read(8);
        std::string code;
        for (int i = 0; i < 3; ++i) code += char(read(8));
        if (role == SignedVideoRole && validLanguageCode(code)) language = code;
    } else {
        for (int i = VideoLength; i < length; ++i) read(8);
    }
    if (!video) return std::nullopt;
    return app;
}
}
