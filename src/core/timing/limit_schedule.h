// [core] When the next game frame may start at a frame limit below the main loop's rate (30 fps): plain arithmetic on nanoseconds, so a
// headless check can run it with a made-up clock (tests/frame_limit, tools/frame_limit_check.py). sa_timing.cpp paceFrame feeds it
// the host clock.
#pragma once

#include <algorithm>
#include <cstdint>

namespace core::timing
{
    // A fixed schedule, one start each `period`. A frame that is late starts at once and the schedule stays where it is, so the next
    // one may come a little sooner: one slow frame does not lower the rate. More than half a period late the schedule starts again
    // from now: a device that never keeps the rate runs as fast as it can, with no burst of frames afterwards. Never a wait longer than one period.
    class LimitSchedule
    {
    public:
        // a frame is ready to start at `now`: when it may (`now` or later)
        uint64_t start(uint64_t now, uint64_t period)
        {
            uint64_t at = due(period);
            if (!m_last || now > at + period / 2 || at > now + period)
                at = now;
            m_last = at;
            return at > now ? at : now;
        }
        bool wouldWait(uint64_t now, uint64_t period) const { return m_last && due(period) > now; }
        void reset() { m_last = 0; }

        // The main loop looks for finished pictures every `loopPeriod`. One that is finished about when it looks is shown now one
        // look sooner, now one later. So the schedule is moved, at most 1 / 64 of a period a frame, while the pictures are
        // finished within a quarter of `loopPeriod` of a look. `waited`: how long the last picture was finished when the loop took it.
        void settle(int64_t waited, uint64_t loopPeriod, uint64_t period)
        {
            if (!m_last || !loopPeriod || waited < 0)
                return;
            const int64_t loop = static_cast<int64_t>(loopPeriod), most = static_cast<int64_t>(period / 64);
            const int64_t off = waited % loop - loop / 2; // from half way between two looks
            if (off > loop / 4 || off < -loop / 4)
                m_last += static_cast<uint64_t>(std::clamp(off, -most, most));
        }

    private:
        uint64_t due(uint64_t period) const { return m_last + period; }
        uint64_t m_last = 0; // the last frame's place in the schedule (0: none yet)
    };
}
