// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "Modulator.h"
#include <atomic>
#include <functional>
#include <optional>

namespace modee {
void readMdi(const std::string& origin, const std::atomic<bool>& stop, bool radio,
             const std::function<void(const MdiSuperframe&, std::optional<double>)>& emitFrame);
}
