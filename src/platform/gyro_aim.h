// [sa] GYRO: the rules of gyro aiming, plain C++ (no SDL, no game): a turning rate from a pad's or the phone's gyroscope becomes
// the angle the camera turns by, as mouse counts, so the gyro feeds the same path as the mouse look (sa_controls.cpp). Checked by
// tools/gyro_check.py; the sensor plumbing is platform_sdl3.cpp, the setting rows sa_controls.cpp (docs/CONTROLS.md "Gyro aiming").
//
// Frame-rate independent: every sensor sample is multiplied by the time since the sample before it (the sensor's own timestamps),
// the angle adds up, and the game takes the sum once per poll - 30 or 144 polls a second turn the same angle for the same hand.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace gyro
{
    enum Mode
    {
        Off = 0,
        WhileAiming = 1,
        Always = 2,
    };

    // below this turning rate (rad/s, about 2 degrees a second) a gyro is taken as lying still: a pad's idle drift stays under it
    constexpr float kDeadZone = 0.035f;
    // samples further apart than this are not joined (a pad that went to sleep, a pause): the gap turns nothing
    constexpr uint64_t kMaxGapNs = 100000000;

    // whether the gyro turns the camera now
    inline bool turnsNow(int mode, bool aiming)
    {
        return mode == Always || (mode == WhileAiming && aiming);
    }

    // Rates in rad/s: yaw positive = turning left (counter-clockwise seen from above), pitch positive = the nose going up. The dead
    // zone is on the two together (their length), and soft: the part above it counts, so the camera does not jump at its edge.
    inline void deadZone(float &yaw, float &pitch, float zone = kDeadZone)
    {
        const float m = std::hypot(yaw, pitch);
        if (m <= zone)
        {
            yaw = pitch = 0.0f;
            return;
        }
        const float k = (m - zone) / m;
        yaw *= k;
        pitch *= k;
    }

    // A game controller held in front of you (SDL_SENSOR_GYRO: x right, y up, z toward you): yaw is the turn about y, pitch about x
    inline void padAxes(const float g[3], float &yaw, float &pitch)
    {
        yaw = g[1];
        pitch = g[0];
    }

    // SDL_DisplayOrientation (1 landscape: the top edge to the left, 2 landscape flipped, 3 portrait, 4 portrait flipped) as quarter
    // turns of the device to the left from portrait
    inline int quarterTurns(int orientation) { return orientation == 1 ? 1 : orientation == 4 ? 2 : orientation == 2 ? 3 : 0; }

    // A phone's own gyroscope (x right, y up, z out of the screen, for the device held its natural way up) with the device turned by
    // `turned` quarter turns to the left. The view runs into the screen: a turn about what is up / right now is the camera's.
    inline void phoneAxes(int turned, const float g[3], float &yaw, float &pitch)
    {
        switch (turned & 3)
        {
        case 1:
            yaw = g[0], pitch = -g[1];
            break;
        case 2:
            yaw = -g[1], pitch = -g[0];
            break;
        case 3:
            yaw = -g[0], pitch = g[1];
            break;
        default:
            yaw = g[1], pitch = g[0];
            break;
        }
    }

    // The angles (radians) the camera has to turn by, summed from the samples
    class Integrator
    {
    public:
        // one reading: the rates (rad/s, as deadZone) at `tsNs` (nanoseconds, any origin, rising). The first one after reset() only starts
        void sample(uint64_t tsNs, float yawRate, float pitchRate)
        {
            if (m_last != 0 && tsNs > m_last && tsNs - m_last <= kMaxGapNs)
            {
                deadZone(yawRate, pitchRate);
                const float dt = static_cast<float>(tsNs - m_last) * 1e-9f;
                m_yaw += yawRate * dt;
                m_pitch += pitchRate * dt;
            }
            m_last = tsNs;
        }
        // what has turned since the last take (radians; yaw left positive, pitch up positive)
        void take(float &yaw, float &pitch)
        {
            yaw = m_yaw;
            pitch = m_pitch;
            m_yaw = m_pitch = 0.0f;
        }
        void reset() { *this = Integrator(); }

    private:
        uint64_t m_last = 0;
        float m_yaw = 0.0f, m_pitch = 0.0f;
    };

    // The mouse counts for a camera turn: `gain` the setting (1 = the camera turns as far as the hand), `radPerCount` what one count
    // turns the camera by (0.0005 x the mouse sensitivity), mouse right = positive dx, mouse up = negative dy. invertY flips the pitch.
    inline void toCounts(float yawRad, float pitchRad, float gain, bool invertY, float radPerCount, float &dx, float &dy)
    {
        const float k = gain / std::max(radPerCount, 1e-6f);
        dx = -yawRad * k;
        dy = -pitchRad * k * (invertY ? -1.0f : 1.0f);
    }
}
