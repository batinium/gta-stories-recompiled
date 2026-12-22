// [android] Aiming by turning the phone, and the game's vibration on the phone's own vibrator. The choices are rows of the game's settings
// menu (src/android/feel.cpp), read twice a second through NativeBridge.phoneFeel; a game has them with the feature "phone_feel" in
// tools/games/<game>.json.
//
// The gyroscope is a rate sensor: the angle turned since the last reading becomes mouse movement (NativeBridge.look), the same way as a
// drag on the screen, so the mouse settings apply on top and there is nothing to recentre. The vibration is the stronger of the pad's two
// motors as the amplitude, while no real controller is connected (SDL rumbles that one).
package io.github.batinium.recomp;

import android.app.Activity;
import android.hardware.Sensor;
import android.hardware.SensorEvent;
import android.hardware.SensorEventListener;
import android.hardware.SensorManager;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.os.VibrationEffect;
import android.os.Vibrator;
import android.util.Log;
import android.view.Display;
import android.view.Surface;

public final class PhoneFeel implements SensorEventListener {
    private static final int OFF = 0, WHILE_AIMING = 1;
    private static final int STATE_AIMING = 2; // src/android/touch_controls.h GameStateBits
    private static final float COUNTS_PER_RADIAN = 400f; // the camera turns as far as the phone at 100 %
    private static final int POLL_MS = 33, CHOICES_EVERY = 15; // polls

    private final Activity activity; // for its display's rotation
    private final SensorManager sensors;
    private final Sensor gyro;
    private final Vibrator vibrator;
    private final boolean canVibrate, amplitude;
    private final Handler handler = new Handler(Looper.getMainLooper());
    private final int[] choices = new int[7]; // feel.cpp: mode, speed, axis, reverse x, reverse y, rumble, strength
    private boolean resumed, listening;
    private int polls, sentAmplitude;
    private long lastNs, sentMs;

    public PhoneFeel(Activity a) {
        activity = a;
        sensors = a.getSystemService(SensorManager.class);
        gyro = sensors != null ? sensors.getDefaultSensor(Sensor.TYPE_GYROSCOPE) : null;
        vibrator = a.getSystemService(Vibrator.class);
        canVibrate = vibrator != null && vibrator.hasVibrator();
        amplitude = canVibrate && vibrator.hasAmplitudeControl();
    }

    private final Runnable poll = new Runnable() {
        @Override
        public void run() {
            try {
                if (polls++ % CHOICES_EVERY == 0) {
                    NativeBridge.phoneFeel(gyro != null, canVibrate, choices);
                    listen(resumed && gyro != null && choices[0] != OFF);
                }
                vibrate(choices[5] != 0 && !NativeBridge.realGamepad() ? NativeBridge.rumbleLevel() : 0);
            } catch (UnsatisfiedLinkError e) {
                return; // no game library in this process
            }
            handler.postDelayed(this, POLL_MS);
        }
    };

    public void resume() {
        resumed = true;
        polls = 0;
        handler.removeCallbacks(poll);
        handler.post(poll);
    }

    public void pause() {
        resumed = false;
        handler.removeCallbacks(poll);
        listen(false);
        stopVibration();
    }

    private void listen(boolean want) {
        if (want == listening)
            return;
        listening = want;
        lastNs = 0;
        if (want)
            sensors.registerListener(this, gyro, SensorManager.SENSOR_DELAY_GAME);
        else
            sensors.unregisterListener(this);
        Log.i("sa", "[gyro] " + (!want ? "off" : choices[0] == WHILE_AIMING ? "on while aiming" : "on"));
    }

    @Override
    @SuppressWarnings("deprecation")
    public void onSensorChanged(SensorEvent e) {
        float dt = lastNs != 0 ? (e.timestamp - lastNs) * 1e-9f : 0;
        lastNs = e.timestamp;
        if (dt <= 0 || dt > 0.1f || !NativeBridge.lookWanted() || (choices[0] == WHILE_AIMING && (NativeBridge.gameState() & STATE_AIMING) == 0))
            return;
        // the sensor's axes are the phone's as held upright: turned to the screen's as it is held now
        Display d = activity.getWindowManager().getDefaultDisplay();
        float x = e.values[0], y = e.values[1], up, right; // rad/s about the screen's up and right axes
        switch (d.getRotation()) {
            case Surface.ROTATION_90: up = x; right = -y; break;
            case Surface.ROTATION_270: up = -x; right = y; break;
            case Surface.ROTATION_180: up = -y; right = -x; break;
            default: up = y; right = x; break;
        }
        float yaw = choices[2] == 1 ? e.values[2] : up; // leaning it: about the axis out of the screen
        // turned left is a movement to the left; the top edge towards you looks up
        float k = COUNTS_PER_RADIAN * choices[1] / 100f * dt;
        float dx = -yaw * k * (choices[3] != 0 ? -1 : 1), dy = -right * k * (choices[4] != 0 ? -1 : 1);
        if (dx != 0 || dy != 0)
            NativeBridge.look(dx, dy);
    }

    @Override
    public void onAccuracyChanged(Sensor sensor, int accuracy) {
    }

    private void vibrate(int motors) {
        if (!canVibrate)
            return;
        float v = Math.max(motors >>> 16, motors & 0xFFFF) / 65535f * choices[6] / 100f;
        if (v < 0.04f) {
            stopVibration();
            return;
        }
        int level = amplitude ? Math.max(1, Math.min(255, Math.round(v * 255))) : 255;
        long now = SystemClock.uptimeMillis();
        if (Math.abs(level - sentAmplitude) > 12 || now - sentMs > 400) { // a new level, or the last one about to run out
            vibrator.vibrate(VibrationEffect.createOneShot(500, level));
            sentAmplitude = level;
            sentMs = now;
        }
    }

    private void stopVibration() {
        if (sentAmplitude != 0)
            vibrator.cancel();
        sentAmplitude = 0;
    }
}
