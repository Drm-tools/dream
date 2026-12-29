// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#if defined(QT_NETWORK_LIB) && defined(HAVE_LIBFDK_AAC)
#include "soundinterface.h"
#include <memory>

// Qt Network receives an Icecast mount. FDK converts ADTS or LOAS into
// stereo PCM for the same capture and encoding path as a sound card.
std::unique_ptr<CSoundInInterface> makeAacStream(const std::string& url,
                                                 const std::atomic<bool>& stop);
#endif
