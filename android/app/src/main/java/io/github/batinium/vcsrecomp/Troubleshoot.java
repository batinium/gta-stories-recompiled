// [android] Troubleshooting switches: the launcher's way to flip the game's env.txt switches on a phone, where nobody can
// edit files/env.txt. Each switch is one or two NAME=value lines the game's native side reads at its start
// (src/android/game_main.cpp loadEnvFile; an environment value wins over the saved setting). Used to find which part of
// the game a problem sits in: change one thing, play, send the report, which names every switch that was on.
//
// Kept apart from CompatMode: its own marker block in the same file, so the two never touch each other's lines. Choices
// are in SharedPreferences "troubleshoot". Pure file and preference code: no Android UI here (the dialog is in
// LauncherActivity).
package io.github.batinium.vcsrecomp;

import android.content.Context;
import android.content.SharedPreferences;
import android.util.Log;

import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.util.ArrayList;
import java.util.List;

final class Troubleshoot {
    private Troubleshoot() {
    }

    static final String BEGIN = "# >>> troubleshooting switches (managed by the launcher, do not edit) >>>";
    static final String END = "# <<< troubleshooting switches <<<";

    static final class Switch {
        final String key, label, help;
        final String[] lines;

        Switch(String key, String label, String help, String... lines) {
            this.key = key;
            this.label = label;
            this.help = help;
            this.lines = lines;
        }
    }

    /** One switch changes one thing. Order: from "the game's threads" to "the phone's side". */
    static final Switch[] ALL = {
            new Switch("no_workers", "No worker threads (render + GS stage)",
                    "The game draws on its main thread only: slower, but no hand-offs between threads. If a freeze goes away, "
                            + "the fault is in those threads. (Compatibility mode includes this and more.)",
                    "PS2X_RENDER_THREAD=0", "PS2X_GS_THREAD=0"),
            new Switch("no_gs_stage", "No GS stage thread only",
                    "Keeps the render worker thread but does the PS2's graphics chip work on it, not on a second thread.",
                    "PS2X_GS_THREAD=0"),
            new Switch("no_even_pace", "Even frame pacing off",
                    "The game stops stepping its frame rate down to half or a third of the screen's rate when frames are slow "
                            + "(the 60, 30, 15 ladder).",
                    "VCS_EVEN_PACE=0"),
            new Switch("orig_timing", "Original timing (PS2 VBlank)",
                    "The game paces itself the way the PS2 did (30 fps) instead of with the phone's clock. If the drops go "
                            + "away, the frame limiter is involved.",
                    "VCS_TIMING=0"),
            new Switch("vsync_on", "Vertical sync on",
                    "Frames wait for the screen's refresh instead of the fastest present mode. Changes how the picture is "
                            + "handed to Android.",
                    "VCS_VSYNC=1"),
            new Switch("no_adpf", "Performance hints off",
                    "Does not tell Android how long each frame's work takes.", "VCS_ADPF=0"),
            new Switch("no_cooling", "No 30 fps heat step-down",
                    "Keeps the frame rate you chose even when the phone reports it is hot. Some phones report heat that "
                            + "is not there.",
                    "VCS_COOLING=0"),
    };

    private static SharedPreferences prefs(Context c) {
        return c.getSharedPreferences("troubleshoot", Context.MODE_PRIVATE);
    }

    static boolean on(Context c, String key) {
        return prefs(c).getBoolean(key, false);
    }

    static void set(Context c, String key, boolean on) {
        prefs(c).edit().putBoolean(key, on).commit();
        apply(c);
    }

    static void clear(Context c) {
        prefs(c).edit().clear().commit();
        apply(c);
    }

    static int count(Context c) {
        int n = 0;
        for (Switch s : ALL)
            if (on(c, s.key))
                n++;
        return n;
    }

    /** The launcher row's value */
    static String summary(Context c) {
        int n = count(c);
        return n == 0 ? "None on" : n + (n == 1 ? " switch on" : " switches on");
    }

    /** Writes (or removes) the managed block; every other line of env.txt stays. Idempotent. */
    static void apply(Context c) {
        File f = CompatMode.envFile(c);
        List<String> keep = new ArrayList<>();
        try {
            if (f.isFile()) {
                boolean inside = false;
                for (String s : Files.readAllLines(f.toPath(), StandardCharsets.UTF_8)) {
                    if (s.trim().equals(BEGIN))
                        inside = true;
                    else if (inside && s.trim().equals(END))
                        inside = false;
                    else if (!inside)
                        keep.add(s);
                }
            }
            List<String> block = new ArrayList<>();
            for (Switch s : ALL)
                if (on(c, s.key))
                    for (String l : s.lines)
                        if (!block.contains(l))
                            block.add(l);
            if (!block.isEmpty()) {
                keep.add(BEGIN);
                keep.addAll(block);
                keep.add(END);
            }
            if (keep.isEmpty()) {
                if (f.isFile() && !f.delete())
                    Log.w("vcs", "[troubleshoot] env.txt could not be removed");
                return;
            }
            File tmp = new File(f.getPath() + ".tmp");
            Files.write(tmp.toPath(), (String.join("\n", keep) + "\n").getBytes(StandardCharsets.UTF_8));
            Files.move(tmp.toPath(), f.toPath(), StandardCopyOption.REPLACE_EXISTING);
            Log.i("vcs", "[troubleshoot] env.txt: " + block.size() + " line(s)");
        } catch (IOException e) {
            Log.w("vcs", "[troubleshoot] env.txt: " + e);
        }
    }

    /** One line for the crash report: which switches are on */
    static String reportLine(Context c) {
        StringBuilder r = new StringBuilder("Troubleshooting switches: ");
        int n = 0;
        for (Switch s : ALL)
            if (on(c, s.key))
                r.append(n++ > 0 ? ", " : "").append(s.key);
        return r.append(n == 0 ? "none" : "").append('\n').toString();
    }
}
