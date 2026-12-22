// [sa] Smooth movement out of the States that arrive (docs/MULTIPLAYER.md): a remote player is shown kDelayMs in the past, between
// the two States around that moment, so a late or lost one does not show. With nothing newer it goes on with the last speed for a
// moment, then stops. Header-only standard C++, no game.
#pragma once

#include "net/protocol.h"

#include <algorithm>
#include <cmath>
#include <deque>

namespace sa_net
{
    class Interpolator
    {
    public:
        // How far in the past: what the line needs and no more. One and a half gaps between two States, so that there is a next one to go
        // to, and half of how late they came lately: the other half is guessed from the speed, which is closer to now and just as even.
        // It follows a line that gets worse by showing time a fifth slower, and comes back a tenth faster.
        static constexpr double kStartMs = 60.0, kMostMs = 250.0, kGaps = 1.5, kOfLate = 0.5, kSpareMs = 5.0, kForgetMs = 1500.0, kSlower = 0.2, kFaster = 0.1;
        static constexpr double kBlendMs = 100.0, kUnseenMs = 500.0;       // news that does not fit what was shown without news: no jump, it fades in
        static constexpr float kBlendMetres = 12.0f;    // further off than this: jump (a car at 40 m/s that stopped dead 150 ms ago is 6 m off)
        static constexpr double kExtrapolateMs = 250.0; // how long a player goes on without news
        static constexpr float kTeleportMetres = 30.0f; // further apart than this: jump, do not glide
        static constexpr size_t kKeep = 48;
        static constexpr int32_t kAnewBelow = 300; // States: five seconds, no datagram is that late

        Interpolator() = default;
        explicit Interpolator(double fixedMs) : m_delay(fixedMs), m_fixed(true) {}
        void reset()
        {
            m_buf.clear(), m_haveOffset = m_shown = false;
            m_late = 0, m_off[0] = m_off[1] = m_off[2] = 0;
        }
        double delay() const { return m_delay; }
        bool empty() const { return m_buf.empty(); }

        // a State that arrived at `nowMs` (the receiver's clock); older ones than the newest are dropped
        bool push(const PlayerState &s, double nowMs)
        {
            double gap = 0;
            if (!m_buf.empty())
            {
                const int32_t dSeq = static_cast<int32_t>(s.seq - m_buf.back().seq), dTime = static_cast<int32_t>(s.time - m_buf.back().time);
                // Somebody who leaves and is back at once counts from one again, and this game may never have heard of it. Said later
                // with a lower number, or far below: a new start. (Their old place stood until the count had caught up, up to minutes.)
                const bool anew = dSeq < 0 && (dTime > 0 || dSeq < -kAnewBelow);
                if (dSeq <= 0 && !anew)
                    return false;
                if (anew || dTime <= 0 || dTime > 10000) // the sender's clock was set anew, or a long silence: start over
                    reset();
                else if (dSeq == 1)
                    gap = dTime;
            }
            // the sender's clock against ours: the smallest delay seen is the truest; it creeps up 1 ms a second, so a clock that
            // runs slower than ours, or a longer way, is followed too
            const double offset = nowMs - static_cast<double>(s.time);
            if (!m_haveOffset || offset < m_offset + (nowMs - m_offsetAt) * 0.001)
                m_offset = offset, m_offsetAt = nowMs, m_haveOffset = true;
            const double late = offset - (m_offset + (nowMs - m_offsetAt) * 0.001);
            m_late = std::max(late, m_late * std::exp(-(nowMs - m_heardAt) / kForgetMs)), m_heardAt = nowMs;
            if (gap > 0)
                m_gap = m_gap > 0 ? m_gap + (std::min(gap, 200.0) - m_gap) * 0.1 : std::min(gap, 200.0);
            if (nowMs - m_shownAt > kUnseenMs) // nobody looks (a menu, a loading screen): nothing to blend from
                m_shown = false, m_off[0] = m_off[1] = m_off[2] = 0;
            PlayerState was, is;
            const bool blends = !m_fixed && m_shown && at(m_shownAt, was);
            m_buf.push_back(s);
            if (m_buf.size() > kKeep)
                m_buf.pop_front();
            if (blends && at(m_shownAt, is))
            {
                for (int i = 0; i < 3; ++i)
                    m_off[i] += was.pos[i] - is.pos[i];
                if (!(std::hypot(m_off[0], m_off[1], m_off[2]) < kBlendMetres))
                    m_off[0] = m_off[1] = m_off[2] = 0;
            }
            return true;
        }

        // the player at `nowMs`; false when nothing is known yet
        bool sample(double nowMs, PlayerState &out)
        {
            if (m_buf.empty())
                return false;
            const double passed = m_shown ? std::clamp(nowMs - m_shownAt, 0.0, 200.0) : 0.0;
            if (!m_fixed)
            {
                const double want = std::min(m_gap > 0 ? kOfLate * m_late + kGaps * m_gap + kSpareMs : kStartMs, kMostMs);
                m_delay = m_shown ? m_delay + std::clamp(want - m_delay, -kFaster * passed, kSlower * passed) : want;
                for (float &o : m_off)
                    o *= static_cast<float>(std::exp(-passed / kBlendMs));
            }
            m_shown = true, m_shownAt = nowMs;
            if (!at(nowMs, out))
                return false;
            for (int i = 0; i < 3; ++i)
                out.pos[i] += m_off[i];
            return true;
        }

        // an angle brought into -pi..pi (any finite input)
        static float wrapAngle(float a) { return std::remainder(a, 2.0f * kPi); }

    private:
        bool at(double nowMs, PlayerState &out) const
        {
            if (m_buf.empty())
                return false;
            const double t = nowMs - (m_offset + (nowMs - m_offsetAt) * 0.001) - m_delay; // on the sender's clock
            if (t >= m_buf.back().time)
            {
                out = m_buf.back();
                const double ahead = std::min(t - out.time, kExtrapolateMs) / 1000.0;
                for (int i = 0; i < 3; ++i)
                    out.pos[i] += out.vel[i] * static_cast<float>(ahead);
                return true;
            }
            size_t i = m_buf.size() - 1;
            while (i > 0 && m_buf[i - 1].time > t)
                --i;
            if (i == 0)
                return out = m_buf.front(), true;
            const PlayerState &a = m_buf[i - 1], &b = m_buf[i];
            const float k = static_cast<float>((t - a.time) / static_cast<double>(b.time - a.time));
            out = k < 0.5f ? a : b; // what cannot be mixed: flags, weapon, model ...
            if (std::hypot(a.pos[0] - b.pos[0], a.pos[1] - b.pos[1], a.pos[2] - b.pos[2]) > kTeleportMetres)
                return true;
            for (int c = 0; c < 3; ++c)
                out.pos[c] = a.pos[c] + (b.pos[c] - a.pos[c]) * k, out.vel[c] = a.vel[c] + (b.vel[c] - a.vel[c]) * k;
            out.heading = wrapAngle(a.heading + wrapAngle(b.heading - a.heading) * k);
            mixQuat(a.quat, b.quat, k, out.quat);
            return true;
        }

        // the normalised mix of two rotations, the short way round
        static void mixQuat(const float a[4], const float b[4], float k, float out[4])
        {
            float dot = 0, len = 0;
            for (int i = 0; i < 4; ++i)
                dot += a[i] * b[i];
            for (int i = 0; i < 4; ++i)
                out[i] = a[i] * (1 - k) + (dot < 0 ? -b[i] : b[i]) * k, len += out[i] * out[i];
            len = len > 1e-6f ? 1.0f / std::sqrt(len) : 1.0f;
            for (int i = 0; i < 4; ++i)
                out[i] *= len;
        }

        std::deque<PlayerState> m_buf; // by time
        double m_delay = kStartMs; // how far in the past it is shown
        bool m_fixed = false, m_shown = false;
        double m_late = 0, m_gap = 0, m_heardAt = 0, m_shownAt = 0;
        float m_off[3] = {}; // what is left of the last surprise
        double m_offset = 0, m_offsetAt = 0;
        bool m_haveOffset = false;
    };
}
