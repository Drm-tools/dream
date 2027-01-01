// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

// Tentative SDC type 5 identifiers for agreed tests in DRM domain 0.
// The legacy values are receive-only. None is a public allocation.
namespace drmapp {
constexpr int Video = 0x5254; // RT
constexpr int Ginga = 0x4749; // GI
constexpr int LegacyVideo = 0xffff;
constexpr int LegacyGinga = 0x0001;
}
