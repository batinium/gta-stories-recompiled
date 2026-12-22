// [android] GTA Stories' own Java in the shared app (the empty one: android/app/src/nopart): what players bring along from the app
// before (OldApp), the PC mods (ModStore) and the mods that app read where they are, opened here for the game.
package io.github.batinium.sarecomp;

import android.app.Activity;
import android.content.Context;
import android.net.Uri;
import android.os.ParcelFileDescriptor;
import android.system.ErrnoException;
import android.system.Os;
import android.util.Log;

import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.ArrayList;
import java.util.List;

final class GamePart {
    private static final List<ParcelFileDescriptor> PLACES = new ArrayList<>(); // open for as long as the game's process lives

    private GamePart() {}

    static void firstStart(Activity a) {
        OldApp.bringAlong(a);
    }

    /** VCS_MODS_PLACES: "<handle>=<fd> ..." of the documents in mods/places.txt (games/stories/vcs/vcs_modfiles.h) */
    static void prepareGame(Activity a) {
        String data = Os.getenv("SA_DATA_DIR");
        File list = new File(data == null ? GameFiles.dataDir(a).getPath() : data, "mods/places.txt");
        if (!list.isFile())
            return;
        StringBuilder env = new StringBuilder();
        try {
            for (String line : Files.readAllLines(list.toPath(), StandardCharsets.UTF_8)) {
                int sp = line.indexOf(' ');
                if (sp <= 0)
                    continue;
                try {
                    ParcelFileDescriptor fd = a.getContentResolver().openFileDescriptor(Uri.parse(line.substring(sp + 1).trim()), "r");
                    if (fd == null)
                        continue;
                    PLACES.add(fd);
                    env.append(env.length() > 0 ? " " : "").append(line, 0, sp).append('=').append(fd.getFd());
                } catch (IOException | RuntimeException e) {
                    Log.w("sa", "[mods] " + line.substring(0, sp) + ": its file is gone (" + e.getMessage() + ")");
                }
            }
            Os.setenv("VCS_MODS_PLACES", env.toString(), true);
        } catch (IOException | ErrnoException e) {
            Log.w("sa", "[mods] places.txt: " + e);
        }
    }

    /** "mods" GAME DATA-FOLDER and a command of games/stories/tools/mods.py */
    static String tool(Context c, String[] args) {
        return args.length > 3 && args[0].equals("mods") ? new ModStore(c, args[1], new File(args[2])).run(args) : "";
    }
}
