// SPDX-License-Identifier: GPL-3.0-or-later
#include "autopilot.hpp"

#include <protocol.hpp>

namespace d2d::autopilot {

// Combat helpers live on Brain::tick; this file keeps the skill pick
// next to the rest of the combat rules the tests call.
// potion thresholds: heal below 45% life, mana below 30%, rejuv below 20%,
// chicken below 15% (or 22% in Hell).

}  // namespace d2d::autopilot
