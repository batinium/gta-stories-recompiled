// [android] What the on-screen controls have to stay clear of: a foldable's hinge, the display's rounded corners and its cutout, handed
// to the native side whenever they change. The game's activity makes one after its library is loaded; pause() and resume() with it.
package io.github.batinium.recomp;

import android.app.Activity;
import android.hardware.Sensor;
import android.hardware.SensorEvent;
import android.hardware.SensorEventListener;
import android.hardware.SensorManager;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import android.view.Display;
import android.view.DisplayCutout;
import android.view.RoundedCorner;

public final class ScreenShape implements SensorEventListener {
    private final Activity activity;
    private final Handler handler = new Handler(Looper.getMainLooper());
    private final SensorManager sensors;
    private final Sensor hinge;
    private float hingeAngle = -1f;

    public ScreenShape(Activity activity) {
        this.activity = activity;
        sensors = activity.getSystemService(SensorManager.class);
        hinge = sensors != null && Build.VERSION.SDK_INT >= 30 ? sensors.getDefaultSensor(Sensor.TYPE_HINGE_ANGLE) : null;
    }

    public void resume() {
        if (hinge != null)
            sensors.registerListener(this, hinge, SensorManager.SENSOR_DELAY_UI);
        send();
    }

    public void pause() {
        handler.removeCallbacksAndMessages(null);
        if (hinge != null)
            sensors.unregisterListener(this);
    }

    /** The screen turned, folded or unfolded: now, and once the turn has settled (the display may report the cutout late) */
    public void changed() {
        send();
        handler.postDelayed(this::send, 300);
    }

    private void send() {
        Display d = display();
        try {
            NativeBridge.fold(hinge != null ? hingeAngle : -1f, d != null ? d.getRotation() : 0);
            NativeBridge.cornerRadius(cornerRadius(d));
            DisplayCutout cut = d != null ? d.getCutout() : null; // for the rotation now
            if (cut != null)
                NativeBridge.cutout(cut.getSafeInsetLeft(), cut.getSafeInsetTop(), cut.getSafeInsetRight(), cut.getSafeInsetBottom());
            else
                NativeBridge.cutout(0, 0, 0, 0);
        } catch (UnsatisfiedLinkError e) {
            Log.w("sa", "screen shape: " + e);
        }
    }

    /** The display the activity is on (Context.getDisplay is Android 11; Android 10 asks the window manager) */
    @SuppressWarnings("deprecation")
    private Display display() {
        return Build.VERSION.SDK_INT >= 30 ? activity.getDisplay() : activity.getWindowManager().getDefaultDisplay();
    }

    /** The largest of the display's four rounded corners' radii in pixels (Android 12+); 0 when it has none or the system does not say */
    private static float cornerRadius(Display d) {
        if (d == null || Build.VERSION.SDK_INT < 31)
            return 0f;
        float r = 0f;
        for (int pos = 0; pos < 4; pos++) { // RoundedCorner.POSITION_TOP_LEFT .. POSITION_BOTTOM_LEFT
            RoundedCorner c = d.getRoundedCorner(pos);
            if (c != null)
                r = Math.max(r, c.getRadius());
        }
        return r;
    }

    @Override
    public void onSensorChanged(SensorEvent e) {
        hingeAngle = e.values[0];
        send();
    }

    @Override
    public void onAccuracyChanged(Sensor s, int accuracy) {
    }
}
