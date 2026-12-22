// A flick of the mouse to one side as ONE push: for games where a stick's push picks the next one (Bully: another person to fight).
// Fed once per picture with how far the motion turns the view, so neither the mouse's DPI nor the frame rate changes what a flick is.
// No game, no clock of its own: tools/mouse_flick_check.py tries it at several frame rates.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>

namespace core::flick
{
    struct Rules // seconds, and shares
    {
        float window = 0.14f;   // only motion of the last moments counts: a slow drift never adds up
        float settle = 0.20f;   // after `on` begins nothing counts: the player is still aiming
        float pause = 0.30f;    // after a flick at least this long nothing
        float sideways = 1.5f;  // sideways it has to be this many times the way up or down
        float stopped = 0.20f;  // the hand counts as resting below this share of a flick
        float longest = 0.25f;  // a longer picture is a hitch or a pause of the game: begin anew
    };

    class Detector
    {
    public:
        // `right`, `up`: how far the view turns in this picture of `seconds`, in any unit `threshold` has too. `on`: a flick means
        // something now. `mark`: kept beside the motion, markBefore() gives it back. Returns 1: a flick to the right, -1: to the left.
        int step(float seconds, float right, float up, bool on, float threshold, float mark = 0.0f, const Rules &rules = {})
        {
            if (!on || threshold <= 0.0f || seconds > rules.longest)
            {
                *this = {};
                return 0;
            }
            m_on += seconds, m_after += seconds;
            if (m_on < rules.settle)
                return 0;
            keep({seconds, right, up, mark});
            float x = 0.0f, y = 0.0f, left = rules.window;
            for (int i = m_count; i-- > 0 && left > 0.0f;)
            {
                const Moment &m = m_moments[static_cast<size_t>(i)];
                const float share = m.seconds > left ? left / m.seconds : 1.0f; // the oldest one may be half out
                x += m.right * share, y += m.up * share;
                left -= m.seconds;
                m_mark = m.mark;
            }
            if (m_way)
            {
                if (m_after >= rules.pause && (std::abs(x) < rules.stopped * threshold || x * static_cast<float>(m_way) < 0.0f))
                    m_way = 0, m_count = 0;
                return 0;
            }
            if (std::abs(x) < threshold || std::abs(x) < rules.sideways * std::abs(y))
                return 0;
            m_way = x > 0.0f ? 1 : -1;
            m_after = 0.0f;
            return m_way;
        }
        float markBefore() const { return m_mark; } // `mark` as it was when the counted motion began

    private:
        struct Moment
        {
            float seconds = 0.0f, right = 0.0f, up = 0.0f, mark = 0.0f;
        };
        static constexpr float kShortest = 0.005f; // shorter pictures share a place, so the window fits at any rate

        void keep(const Moment &m)
        {
            if (m_count && m_moments[static_cast<size_t>(m_count - 1)].seconds < kShortest)
            {
                Moment &last = m_moments[static_cast<size_t>(m_count - 1)];
                last.seconds += m.seconds, last.right += m.right, last.up += m.up;
                return;
            }
            if (m_count == static_cast<int>(m_moments.size()))
            {
                std::move(m_moments.begin() + 1, m_moments.end(), m_moments.begin());
                --m_count;
            }
            m_moments[static_cast<size_t>(m_count++)] = m;
        }

        std::array<Moment, 48> m_moments{}; // the newest last
        int m_count = 0, m_way = 0;         // m_way: the last flick's, until the hand rests
        float m_on = 0.0f, m_after = 0.0f, m_mark = 0.0f;
    };
}
