// [android] See feel.h.
#include "android/feel.h"

#include "settings/settings.h"
#include "util/settings_rows.h"

#include <jni.h>

#include <algorithm>
#include <atomic>
#include <iterator>

namespace
{
    // read by Java's threads: the registry's values, kept here as they change
    std::atomic<int> g_mode{0}, g_speed{100}, g_axis{0}, g_invertX{0}, g_invertY{0}, g_rumble{1}, g_strength{100};
    std::atomic<bool> g_hasGyro{true}, g_hasVibrator{true};

    void feelRow(settings::Spec s, std::atomic<int> &value, const std::atomic<bool> &has, const char *missing)
    {
        value.store(s.defaultValue, std::memory_order_relaxed);
        s.onChange = [&value](int v) { value.store(v, std::memory_order_relaxed); };
        s.locked = [&has] { return !has.load(std::memory_order_relaxed); };
        s.lockedValue = 0;
        s.lockedNote = missing;
        settings::add(std::move(s));
    }
}

void sa_android::registerFeelSettings()
{
    using settings::Type;
    const settings::Rows gyro{"Phone", "Gyro aiming"}, rumble{"Phone", "Phone vibration"};
    constexpr const char *kNoGyro = "This phone has no gyroscope.", *kNoVibrator = "This device cannot vibrate.";

    settings::Spec s = gyro.spec("gyro.mode", "Aim by turning the phone", "The camera follows the phone's movement.", Type::Choice, 0, "SA_GYRO");
    s.choices = {{"Off", 0}, {"While aiming", 1}, {"Always", 2}};
    feelRow(s, g_mode, g_hasGyro, kNoGyro);

    s = gyro.spec("gyro.speed", "Gyro speed", "At 100 % the camera turns as far as the phone does.", Type::Integer, 100, "SA_GYRO_SPEED");
    s.min = 10, s.max = 400, s.format = "%d %%";
    feelRow(s, g_speed, g_hasGyro, kNoGyro);

    s = gyro.spec("gyro.axis", "Look left and right by", "Turn the phone as if you looked around with it, or lean it like a steering wheel.", Type::Choice, 0, "SA_GYRO_AXIS");
    s.choices = {{"Turning it", 0}, {"Leaning it", 1}};
    feelRow(s, g_axis, g_hasGyro, kNoGyro);

    feelRow(gyro.spec("gyro.invert_x", "Reverse left and right", "For the gyro only.", Type::Toggle, 0, "SA_GYRO_INVERT_X"), g_invertX, g_hasGyro, kNoGyro);
    feelRow(gyro.spec("gyro.invert_y", "Reverse up and down", "For the gyro only.", Type::Toggle, 0, "SA_GYRO_INVERT_Y"), g_invertY, g_hasGyro, kNoGyro);

    feelRow(rumble.spec("rumble.phone", "Vibrate the phone", "The phone vibrates where a controller would. A connected controller vibrates by itself.",
                    Type::Toggle, 1, "SA_PHONE_RUMBLE"), g_rumble, g_hasVibrator, kNoVibrator);
    s = rumble.spec("rumble.phone_strength", "Vibration strength", "How strongly the phone vibrates.", Type::Integer, 100, "SA_PHONE_RUMBLE_STRENGTH");
    s.min = 0, s.max = 100, s.format = "%d %%";
    feelRow(s, g_strength, g_hasVibrator, kNoVibrator);
}

extern "C"
{
    // NativeBridge.phoneFeel: what the phone has goes in, the rows' values come out (PhoneFeel.java has the order)
    JNIEXPORT void JNICALL Java_io_github_batinium_recomp_NativeBridge_phoneFeel(JNIEnv *env, jclass, jboolean hasGyro, jboolean hasVibrator, jintArray out)
    {
        g_hasGyro.store(hasGyro != JNI_FALSE, std::memory_order_relaxed);
        g_hasVibrator.store(hasVibrator != JNI_FALSE, std::memory_order_relaxed);
        const std::atomic<int> *const values[] = {&g_mode, &g_speed, &g_axis, &g_invertX, &g_invertY, &g_rumble, &g_strength};
        jint v[std::size(values)];
        for (size_t i = 0; i < std::size(values); ++i)
            v[i] = values[i]->load(std::memory_order_relaxed);
        env->SetIntArrayRegion(out, 0, std::min<jsize>(env->GetArrayLength(out), static_cast<jsize>(std::size(values))), v);
    }
}
