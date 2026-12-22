// [android] Which way up the game may be held: the setting display.orientation of every game (src/core/display/orientation.h). The
// game's activity reads it from the settings file before the first frame, and gets a message when it changes in the game's menu
// (src/platform/orientation.cpp). Shared by every game's app.
package io.github.batinium.recomp;

import android.app.Activity;
import android.content.pm.ActivityInfo;
import android.graphics.Point;
import android.graphics.Rect;
import android.os.Build;
import android.util.Log;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileReader;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;

import org.json.JSONException;
import org.json.JSONObject;

public final class ScreenOrientation {
    public static final int MSG_ORIENTATION = 0x8003; // SDLActivity.onUnhandledMessage
    public static final int AUTO = 0, PORTRAIT = 1, LANDSCAPE = 2; // platform::Orientation
    private static final String KEY = "display.orientation";

    private final Activity activity;
    private final int free; // what Auto asks for: SCREEN_ORIENTATION_FULL_SENSOR, or FULL_USER (keeps the phone's rotation lock)
    private int choice;

    public ScreenOrientation(Activity activity, int choice, int free) {
        this.activity = activity;
        this.choice = choice;
        this.free = free;
    }

    /** The player's choice in the game's settings file, `byDefault` when it has none. A .json file has it under "settings". */
    public static int read(File ini, int byDefault) {
        if (ini.getName().endsWith(".json"))
            return readJson(ini, byDefault);
        try (BufferedReader r = new BufferedReader(new FileReader(ini))) {
            for (String line; (line = r.readLine()) != null; ) {
                int eq = line.indexOf('=');
                if (eq > 0 && line.substring(0, eq).trim().equals(KEY)) {
                    int v = Integer.parseInt(line.substring(eq + 1).trim());
                    return v >= AUTO && v <= LANDSCAPE ? v : byDefault;
                }
            }
        } catch (IOException | NumberFormatException e) {
            return byDefault; // no file yet, or not ours to understand: the game says the same
        }
        return byDefault;
    }

    private static int readJson(File file, int byDefault) {
        try {
            JSONObject settings = new JSONObject(new String(Files.readAllBytes(file.toPath()), StandardCharsets.UTF_8)).optJSONObject("settings");
            int v = settings == null ? byDefault : settings.optInt(KEY, byDefault);
            return v >= AUTO && v <= LANDSCAPE ? v : byDefault;
        } catch (IOException | JSONException e) {
            return byDefault;
        }
    }

    public void choose(int newChoice) {
        choice = newChoice;
        apply();
    }

    /** Asks the system for the way up; again when the screen in use changes (a phone folded or unfolded). A nearly square screen
     *  turns freely: Android letterboxes an app that asks for one way there. */
    public void apply() {
        int want = free;
        if (choice != AUTO && !nearlySquare())
            want = choice == PORTRAIT ? ActivityInfo.SCREEN_ORIENTATION_SENSOR_PORTRAIT : ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE;
        if (activity.getRequestedOrientation() == want)
            return;
        Log.i("sa", "[orientation] " + (want == free ? "any way up" : choice == PORTRAIT ? "portrait" : "landscape"));
        activity.setRequestedOrientation(want);
    }

    @SuppressWarnings("deprecation")
    private boolean nearlySquare() {
        int w, h;
        if (Build.VERSION.SDK_INT >= 30) {
            Rect b = activity.getWindowManager().getMaximumWindowMetrics().getBounds();
            w = b.width();
            h = b.height();
        } else { // Android 10
            Point p = new Point();
            activity.getWindowManager().getDefaultDisplay().getRealSize(p);
            w = p.x;
            h = p.y;
        }
        return Math.min(w, h) >= Math.max(w, h) * 0.8f;
    }
}
