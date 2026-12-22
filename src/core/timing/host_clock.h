// [core] The host clock both games pace their frames on (San Andreas' sa_timing.cpp, Bully's pacing.cpp): steady_clock nanoseconds
// (util/clock.h's), unsigned, as LimitSchedule and the frame stamps take them. Only differences mean something.
#pragma once

#include "util/clock.h"

#include <cstdint>

namespace core::timing
{
    inline uint64_t hostNs() { return static_cast<uint64_t>(sa_clock::nowNs()); }
}
