// [android] The plain-Java half of picking a mod in the launcher (LauncherBridge.stage): copying a picked document into the
// app's cache while the storage has room, and a name that is safe to show and to use for the copy. No Android classes, so it is checked
// on a computer's JVM (ModImportCheck, python3 tools/android.py mods-check). What is safe to install, where it goes and the
// mod list are decided by the shared C++ installer (src/core/mods/mod_install.h, the launcher's Mods page), not here.
package io.github.batinium.sarecomp;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.Locale;

final class ModImport {
    private ModImport() {}

    /** Left free on the phone after a copy: a full storage stops other apps too (the installer keeps as much, src/core/mods/mod_limits.h) */
    static final long RESERVE = 1024L << 20;

    /** One copy under way, a file or a whole folder: how far it is, what may still be written, and Cancel from another thread */
    static final class Copy {
        private final long room;
        private volatile long done;
        private volatile boolean cancelled, full;

        Copy(long room) {
            this.room = room;
        }

        /** a copy to `where`: as much as is free there, less RESERVE */
        static Copy to(File where) {
            return new Copy(Math.max(0, where.getUsableSpace() - RESERVE));
        }

        /** `n` bytes are about to be written; false: stop */
        boolean take(int n) {
            if (done + n > room)
                full = true;
            if (full || cancelled)
                return false;
            done += n;
            return true;
        }

        void cancel() {
            cancelled = true;
        }

        boolean cancelled() {
            return cancelled;
        }

        boolean full() {
            return full;
        }

        long done() {
            return done;
        }

        long room() {
            return room;
        }
    }

    /** "12.1 GB", "340 MB" */
    static String sizeText(long bytes) {
        return bytes >= 1000L << 20 ? String.format(Locale.ROOT, "%.1f GB", bytes / (double) (1L << 30)) : Math.max(1, bytes >> 20) + " MB";
    }

    /** Copies `in` to `out`. null when done, else why not (the partial copy is deleted). */
    static String copyFile(InputStream in, File out, Copy copy) {
        byte[] buf = new byte[1 << 16];
        try (OutputStream os = new FileOutputStream(out)) {
            for (int n; (n = in.read(buf)) > 0; ) {
                if (!copy.take(n)) {
                    os.close();
                    //noinspection ResultOfMethodCallIgnored
                    out.delete();
                    return copy.full() ? "not enough free space" : "cancelled";
                }
                os.write(buf, 0, n);
            }
        } catch (IOException e) {
            //noinspection ResultOfMethodCallIgnored
            out.delete();
            return "could not copy the file (" + e.getMessage() + ")";
        }
        return null;
    }

    /** A picked document's name, safe to show and to pass on (no folders, not empty) */
    static String displayName(String name, int index) {
        if (name == null || name.trim().isEmpty())
            return "mod-" + index;
        String n = name.replace('\\', '/');
        n = n.substring(n.lastIndexOf('/') + 1).trim();
        return n.isEmpty() || n.equals(".") || n.equals("..") ? "mod-" + index : n;
    }
}
