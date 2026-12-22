// [android] Where the installed mods live: the phone, or an SD card (Settings > Device > Mod storage). Only they can be big and are
// the app's own: the disc is read where the player has it, and saves, settings, the game pack and the GPU drivers stay in the phone's
// storage (code is never loaded from a card, a card pulled out loses no save). The card's folder is the app's own there
// (getExternalFilesDirs: Android/data/<app>/files, no permission needed; Android deletes it with the app), and files/userdata/mods
// becomes a symbolic link to mods/ in it, so every path the game and the launcher use stays the same. How a move keeps every file:
// StorageMove. This class knows the cards and what else is going on; the dialogs are StorageUi's.
package io.github.batinium.sarecomp;

import android.content.Context;
import android.os.Environment;
import android.os.ParcelFileDescriptor;
import android.os.storage.StorageManager;
import android.os.storage.StorageVolume;
import android.util.Log;

import java.io.File;
import java.io.IOException;
import java.util.ArrayList;
import java.util.List;

final class StorageChoice {
    /** the job that runs now (a move, or the end of a stopped one); the game and installs wait for it */
    private static volatile StorageMove running;
    private static volatile String result; // of the last job, until the dialog has shown it

    private StorageChoice() {}

    /** A removable card the app may write to */
    static final class Volume {
        final File dir; // Android/data/<app>/files on it
        final String label;

        Volume(File dir, String label) {
            this.dir = dir;
            this.label = label;
        }

        File mods() {
            return new File(dir, "mods");
        }
    }

    private static StorageMove mover(Context c) {
        return new StorageMove(GameFiles.dataDir(c)) {
            @Override
            void dropCache(File f) {
                try (ParcelFileDescriptor fd = ParcelFileDescriptor.open(f, ParcelFileDescriptor.MODE_READ_ONLY)) {
                    LauncherBridge.dropFileCache(fd.getFd());
                } catch (IOException ignored) {
                    // comparing may then read the copy in memory
                }
            }
        };
    }

    /** the cards that are in now (the first entry of getExternalFilesDirs is the phone's own shared storage) */
    static List<Volume> cards(Context c) {
        List<Volume> list = new ArrayList<>();
        StorageManager sm = c.getSystemService(StorageManager.class);
        for (File d : c.getExternalFilesDirs(null)) {
            try {
                if (d == null || Environment.isExternalStorageEmulated(d) || !Environment.isExternalStorageRemovable(d)
                        || !Environment.MEDIA_MOUNTED.equals(Environment.getExternalStorageState(d)))
                    continue;
                StorageVolume v = sm != null ? sm.getStorageVolume(d) : null;
                String label = v != null ? v.getDescription(c) : null;
                list.add(new Volume(d, label != null && !label.isEmpty() ? label : "SD card"));
            } catch (IllegalArgumentException ignored) {
                // pulled out just now
            }
        }
        return list;
    }

    private static File modsDir(Context c) {
        return new File(GameFiles.dataDir(c), "mods");
    }

    static StorageMove.State state(Context c) {
        return new StorageMove(GameFiles.dataDir(c)).state();
    }

    static boolean isCurrent(Context c, Volume v) {
        return new StorageMove(GameFiles.dataDir(c)).linkTarget().equals(v.mods().getAbsolutePath());
    }

    /** one line for Settings, in the app's own words (the launcher shows it as is) */
    static String line(Context c) {
        if (running != null)
            return "Moving the mods";
        switch (state(c)) {
            case CARD:
                return "SD card (" + ModImport.sizeText(modsDir(c).getUsableSpace()) + " free)";
            case CARD_MISSING:
                return "SD card, not there";
            default:
                return "Phone (" + ModImport.sizeText(GameFiles.dataDir(c).getUsableSpace()) + " free)";
        }
    }

    static boolean busy() {
        return running != null;
    }

    static void cancel() {
        StorageMove m = running;
        if (m != null)
            m.cancelled = true;
    }

    /** "3.1 GB of 8.0 GB copied and checked" for the dialog */
    static String progress() {
        StorageMove m = running;
        return m == null || m.total <= 0 ? ""
                : ModImport.sizeText(Math.min(m.done, m.total)) + " of " + ModImport.sizeText(m.total) + " copied and checked";
    }

    /** the finished job's words, once */
    static String takeResult() {
        String r = result;
        result = null;
        return r;
    }

    /** "" when the mods can be moved now, else why not (shown as it is); `to` null: the phone */
    static String problem(Context c, Volume to) {
        if (running != null)
            return "The mods are being moved.";
        if (LauncherBridge.gameAlive() || DeviceInfo.gameRunning(c))
            return "Stop the game first.";
        if (ModsFolder.busy())
            return "New mods are being copied in. Try again in a moment.";
        if (state(c) == StorageMove.State.CARD_MISSING)
            return to == null ? "" : "The card with your mods is not in the phone.";
        return to == null || to.dir.canWrite() ? "" : "The card can't be written to.";
    }

    /** "" when there is room for the mods, else what to say. Counts every file: not on the UI thread. */
    private static String roomProblem(Context c, Volume to) {
        long[] size = StorageMove.measure(modsDir(c));
        long need = size[1] + StorageMove.MARGIN + (to != null ? size[0] << 16 : 0); // a card gives every file whole blocks
        long free = (to != null ? to.dir : GameFiles.dataDir(c)).getUsableSpace();
        return free >= need ? "" : "Not enough room: " + ModImport.sizeText(need) + " needed, " + ModImport.sizeText(free) + " free.";
    }

    private interface Job {
        String run(StorageMove m) throws IOException;
    }

    private static boolean run(Context c, String failed, Job job) {
        StorageMove m = mover(c);
        synchronized (StorageChoice.class) {
            if (running != null)
                return false;
            running = m;
        }
        new Thread(() -> {
            String r;
            File marker = StorageMove.marker(m.data);
            try {
                //noinspection ResultOfMethodCallIgnored
                marker.createNewFile();
                r = job.run(m);
            } catch (IOException | RuntimeException e) {
                Log.w("sa", "mod storage: " + e);
                r = m.cancelled ? "Cancelled. No mod was deleted." : failed + " (" + e.getMessage() + ")";
            } finally {
                //noinspection ResultOfMethodCallIgnored
                marker.delete();
            }
            result = r;
            running = null;
        }, "mod-storage").start();
        return true;
    }

    /** Moves the mods to the card `to`, or to the phone (null), on a thread of its own */
    static boolean move(Context c, Volume to) {
        boolean missing = state(c) == StorageMove.State.CARD_MISSING;
        return run(c, "The mods were not moved and are where they were.", m -> {
            String noRoom = missing ? "" : roomProblem(c, to);
            if (!noRoom.isEmpty())
                return noRoom;
            if (to != null)
                m.toCard(to.dir);
            else
                m.toPhone();
            return to != null ? "Your mods are on the SD card now."
                    : missing ? "New mods go to the phone now. The ones on the card are still there." : "Your mods are on the phone now.";
        });
    }

    /** First thing at a start, before anything makes or reads the mods folder: a stopped move is put right (renames only) */
    static void recover(Context c) {
        if (running == null && !DeviceInfo.gameRunning(c))
            mover(c).quick();
    }

    /** and what has to read files: true when there is something to do; it runs then, with the game kept waiting */
    static boolean finishStopped(Context c) {
        if (running != null || DeviceInfo.gameRunning(c) || ModsFolder.busy())
            return false;
        List<File> dirs = new ArrayList<>();
        for (Volume v : cards(c))
            dirs.add(v.dir);
        return mover(c).unfinished(dirs) && run(c, "The last move of the mods could not be finished. No mod was deleted.", m -> {
            m.finish(dirs);
            return "";
        });
    }
}
