// [android] Players who had the GTA Stories app before this one (up to 0.3.4) keep what they had. The saves, mods, music, vcs.ini and the
// GPU drivers stay in the folders they were in, which this app uses too (files/userdata, files/userdata-lcs, files/gpu_drivers); only what
// that app kept in its own preferences is written where this one looks. Done once, at the first start, in steps that can be repeated: the
// mark is set after everything was read back, and nothing the player had is deleted (the old compatibility block in env.txt, which is this
// app's safe graphics now, is taken out; an old game library goes when its city's new game pack is in).
package io.github.batinium.sarecomp;

import android.app.Activity;
import android.content.Context;
import android.content.SharedPreferences;
import android.util.DisplayMetrics;
import android.util.Log;

import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;

final class OldApp {
    private static final String MARK = "shared_app"; // in the preferences "vcs"
    private static final List<String> CITIES = Arrays.asList("lcs", "vcs");
    // the old layout's groups in the order of the shared one's: stick, D-pad, L1 L2 Select, R1 R2 Start, face buttons, R3
    private static final int[] OLD_GROUP = {0, 1, 4, 5, 2, 3};
    private static final String COMPAT_BEGIN = "# >>> compatibility mode", COMPAT_END = "# <<< compatibility mode";

    private OldApp() {}

    static void bringAlong(Activity a) {
        dropOldLibraries(a);
        SharedPreferences old = a.getSharedPreferences("vcs", Context.MODE_PRIVATE);
        if (old.getBoolean(MARK, false))
            return;
        try {
            Map<String, String> discs = discs(a, old), ini = new LinkedHashMap<>(discs), launcher = new LinkedHashMap<>();
            feel(a, ini);
            addMissing(new File(a.getFilesDir(), BuildConfig.GAME_SETTINGS), ini);
            String city = old.getString("game", null);
            if (city == null && !discs.isEmpty()) // never chosen: the one whose disc is there
                city = discs.containsKey("iso.lcs") ? "lcs" : "vcs";
            if (city != null)
                launcher.put("game", city);
            addMissing(new File(a.getFilesDir(), "launcher.ini"), launcher);
            touch(a);
            SharedPreferences driver = a.getSharedPreferences("gpu_driver", Context.MODE_PRIVATE);
            if (!driver.contains("selected") && driver.contains("active"))
                driver.edit().putString("selected", driver.getString("active", "")).commit();
            compatibility(a);
            old.edit().putBoolean(MARK, true).commit();
            Log.i("sa", "[update] taken over from the app before: " + ini.keySet() + " " + launcher);
        } catch (IOException | RuntimeException e) {
            Log.e("sa", "[update] not done yet, again at the next start: " + e); // everything old is still there
        }
    }

    /** "iso.<city>" -> the disc's address: the picked document (its read permission is still held) or a copy pushed over USB */
    private static Map<String, String> discs(Context c, SharedPreferences old) {
        Map<String, String> out = new LinkedHashMap<>();
        File dir = c.getExternalFilesDir(null);
        for (String city : CITIES) {
            String after = city.equals("vcs") ? "" : "." + city, disc = old.getString("disc.uri" + after, null);
            File pushed = new File(dir, city.equals("vcs") ? "disc.iso" : "disc-" + city + ".iso");
            if (disc == null && pushed.isFile())
                disc = pushed.getAbsolutePath();
            // before both cities had a place each, a Liberty City disc was kept under Vice City's name
            String its = old.getString("disc.game" + after, city);
            if (disc != null)
                out.putIfAbsent("iso." + (CITIES.contains(its) ? its : city), disc);
        }
        return out;
    }

    /** Aiming by turning the phone and its vibration: rows of the settings menu now */
    private static void feel(Context c, Map<String, String> ini) {
        SharedPreferences p = c.getSharedPreferences("touch_controls", Context.MODE_PRIVATE);
        String[][] whole = {{"gyro", "gyro.mode"}, {"gyro_sens", "gyro.speed"}, {"gyro_axis", "gyro.axis"}, {"rumble_strength", "rumble.phone_strength"}};
        for (String[] k : whole)
            if (p.contains(k[0]))
                ini.put(k[1], String.valueOf(p.getInt(k[0], 0)));
        String[][] flags = {{"gyro_invert_x", "gyro.invert_x"}, {"gyro_invert_y", "gyro.invert_y"}, {"rumble", "rumble.phone"}};
        for (String[] k : flags)
            if (p.contains(k[0]))
                ini.put(k[1], p.getBoolean(k[0], false) ? "1" : "0");
        if (p.getBoolean("portrait_outer", false))
            ini.put("display.orientation", "0"); // "Portrait mode": every way up
    }

    /** The touch buttons' size, transparency and places: the same preferences file, other forms */
    private static void touch(Activity a) {
        SharedPreferences p = a.getSharedPreferences("touch_controls", Context.MODE_PRIVATE);
        SharedPreferences.Editor e = p.edit();
        Map<String, ?> all = p.getAll();
        if (all.get("scale") instanceof Float && !p.contains("size"))
            e.putInt("size", Math.max(70, Math.min(140, Math.round((Float) all.get("scale") * 100))));
        if (all.get("opacity") instanceof Float) // read as a whole number from now on
            e.putInt("opacity", Math.max(30, Math.min(100, Math.round((Float) all.get("opacity") * 100))));
        Map<Integer, float[]> moved = layout(a, all);
        for (int g = 0; g < OLD_GROUP.length; g++) {
            float[] by = moved.get(OLD_GROUP[g]);
            if (by != null && !p.contains("group" + g + "_x"))
                e.putFloat("group" + g + "_x", by[0]).putFloat("group" + g + "_y", by[1]);
        }
        e.commit();
    }

    /** The old layout had a version for every screen: this one's held sideways, else held upright, else any */
    @SuppressWarnings("deprecation")
    private static Map<Integer, float[]> layout(Activity a, Map<String, ?> all) {
        DisplayMetrics dm = new DisplayMetrics();
        a.getWindowManager().getDefaultDisplay().getRealMetrics(dm);
        float u = (dm.xdpi + dm.ydpi) / 2 / 135f;
        if (!(u > dm.density * 0.6f && u < dm.density * 1.6f))
            u = dm.density;
        int w = Math.round(dm.widthPixels / u / 40), h = Math.round(dm.heightPixels / u / 40);
        List<String> screens = new ArrayList<>(Arrays.asList(Math.max(w, h) + "x" + Math.min(w, h), Math.min(w, h) + "x" + Math.max(w, h)));
        for (String k : all.keySet())
            if (k.indexOf('@') > 0)
                screens.add(k.substring(k.indexOf('@') + 1));
        for (String screen : screens) {
            Map<Integer, float[]> out = new LinkedHashMap<>();
            Object v2 = all.get("layout@" + screen);
            if (v2 instanceof String)
                for (String part : ((String) v2).split(";"))
                    if (part.matches("g\\d+:.*"))
                        put(out, Integer.parseInt(part.substring(1, part.indexOf(':'))), part.substring(part.indexOf(':') + 1).split(","));
            for (int g = 0; v2 == null && g < 7; g++)
                if (all.get("group" + g + "@" + screen) instanceof String)
                    put(out, g, ((String) all.get("group" + g + "@" + screen)).split(" "));
            if (!out.isEmpty())
                return out;
        }
        return new LinkedHashMap<>();
    }

    private static void put(Map<Integer, float[]> out, int group, String[] numbers) {
        try {
            if (numbers.length >= 2)
                out.put(group, new float[] {Float.parseFloat(numbers[0]), Float.parseFloat(numbers[1])});
        } catch (NumberFormatException ignored) { // that group stays where it is by default
        }
    }

    /** Compatibility mode is this app's safe graphics: on for this build, its old block out of env.txt */
    private static void compatibility(Context c) throws IOException {
        if (c.getSharedPreferences("compat", Context.MODE_PRIVATE).getBoolean("on", false))
            LaunchGuard.setSafeGraphics(DeviceInfo.logsDir(c), BuildConfig.SA_BUILD_TAG);
        File env = new File(c.getFilesDir(), "env.txt");
        if (!env.isFile())
            return;
        List<String> lines = Files.readAllLines(env.toPath(), StandardCharsets.UTF_8), keep = new ArrayList<>();
        boolean inside = false;
        for (String line : lines) {
            inside |= line.startsWith(COMPAT_BEGIN);
            if (!inside)
                keep.add(line);
            inside &= !line.startsWith(COMPAT_END);
        }
        if (keep.size() < lines.size())
            replace(env, keep);
    }

    /** `values` into a file of key=value lines, for the keys it does not have; read back before it counts as done */
    private static void addMissing(File file, Map<String, String> values) throws IOException {
        List<String> lines = file.isFile() ? new ArrayList<>(Files.readAllLines(file.toPath(), StandardCharsets.UTF_8)) : new ArrayList<>();
        int before = lines.size();
        for (Map.Entry<String, String> v : values.entrySet()) {
            boolean there = false;
            for (String line : lines)
                there |= line.trim().startsWith(v.getKey() + "=");
            if (!there)
                lines.add(v.getKey() + "=" + v.getValue());
        }
        if (lines.size() > before)
            replace(file, lines);
    }

    private static void replace(File file, List<String> lines) throws IOException {
        File part = new File(file.getPath() + ".part");
        Files.write(part.toPath(), lines, StandardCharsets.UTF_8);
        if (!Files.readAllLines(part.toPath(), StandardCharsets.UTF_8).equals(lines) || !part.renameTo(file))
            throw new IOException("can't write " + file.getName());
    }

    /** The app before kept a city's game library in files/game: no use to this one, gone when the city's game pack is in */
    private static void dropOldLibraries(Context c) {
        for (String city : CITIES)
            if (new File(c.getFilesDir(), "pack/" + city + "/lib" + city + "_game.so").isFile())
                GpuDrivers.deleteTree(new File(c.getFilesDir(), "game/" + city));
    }
}
