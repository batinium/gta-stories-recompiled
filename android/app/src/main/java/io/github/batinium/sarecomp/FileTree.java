// [android] Folders copied and compared for StorageMove: every file synced to the disk, read back from it (dropCache) and compared byte by
// byte, links never followed into, Cancel between two blocks. Plain Java, checked with it (StorageMoveCheck).
package io.github.batinium.sarecomp;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.channels.FileChannel;
import java.nio.file.Files;
import java.nio.file.LinkOption;
import java.nio.file.StandardOpenOption;
import java.util.Arrays;
import java.util.HashSet;
import java.util.Locale;
import java.util.Set;

class FileTree {
    volatile boolean cancelled;
    /** for the progress line: bytes copied and compared so far, and what both come to */
    volatile long done, total;

    /** the check stops the move here, as a killed app or a pulled card would */
    void step(String name) throws IOException {}

    /** forget the system's copy of the file in memory, so that comparing reads the card itself (a bad card fails here) */
    void dropCache(File f) {}

    static boolean isLink(File f) {
        return Files.isSymbolicLink(f.toPath());
    }

    static boolean there(File f) {
        return Files.exists(f.toPath(), LinkOption.NOFOLLOW_LINKS);
    }

    /** [files, bytes] of a folder (links inside are not followed) */
    static long[] measure(File f) {
        long[] t = {0, 0};
        File[] kids = f.listFiles();
        if (kids != null)
            for (File k : kids) {
                boolean dir = !isLink(k) && k.isDirectory();
                long[] s = dir ? measure(k) : new long[] {1, isLink(k) ? 0 : k.length()};
                t[0] += s[0];
                t[1] += s[1];
            }
        return t;
    }

    /** is there a file anywhere in it */
    static boolean holdsFiles(File f) {
        File[] kids = f.listFiles();
        if (kids != null)
            for (File k : kids)
                if (isLink(k) || !k.isDirectory() || holdsFiles(k))
                    return true;
        return false;
    }

    /** the first name a card's file system refuses (FAT, exFAT), or the second of two that are one name there; null: all fit */
    static String refusedName(File dir) {
        File[] kids = dir.listFiles();
        Set<String> seen = new HashSet<>();
        if (kids != null)
            for (File k : kids) {
                String n = k.getName();
                char last = n.charAt(n.length() - 1);
                boolean bad = last == '.' || last == ' ' || n.length() > 255 || !seen.add(n.toLowerCase(Locale.ROOT));
                for (int i = 0; i < n.length() && !bad; ++i)
                    bad = n.charAt(i) < 32 || "\"*/:<>?\\|".indexOf(n.charAt(i)) >= 0;
                if (bad)
                    return dir.getName() + "/" + n;
                String below = k.isDirectory() && !isLink(k) ? refusedName(k) : null;
                if (below != null)
                    return below;
            }
        return null;
    }

    // ---- copying and comparing ---------------------------------------------------------------------------------------------------

    void alive() throws IOException {
        if (cancelled)
            throw new IOException("cancelled");
    }

    static File[] list(File dir) throws IOException {
        File[] kids = dir.listFiles();
        if (kids == null)
            throw new IOException("can't read the folder " + dir.getName());
        Arrays.sort(kids);
        return kids;
    }

    static void syncDir(File dir) {
        try (FileChannel c = FileChannel.open(dir.toPath(), StandardOpenOption.READ)) {
            c.force(true);
        } catch (IOException ignored) {
            // some file systems can't; the files themselves were synced
        }
    }

    void copyTree(File from, File to) throws IOException {
        alive();
        if (isLink(from))
            throw new IOException("a link among the mods: " + from.getName());
        if (there(to))
            throw new IOException("two names that are one on the card: " + from.getName());
        if (from.isDirectory()) {
            if (!to.mkdir())
                throw new IOException("can't make the folder " + from.getName());
            for (File k : list(from))
                copyTree(k, new File(to, k.getName()));
            syncDir(to);
        } else {
            try (InputStream in = new FileInputStream(from); FileOutputStream out = new FileOutputStream(to)) {
                byte[] buf = new byte[1 << 18];
                for (int n; (n = in.read(buf)) > 0; done += n) {
                    alive();
                    out.write(buf, 0, n);
                }
                out.getFD().sync(); // a power cut later must not find an empty file where a checked one was
            }
            dropCache(to);
            step("file copied");
        }
        //noinspection ResultOfMethodCallIgnored
        to.setLastModified(from.lastModified()); // the mod list's "did it work" notes go by size and time; best effort on a card
    }

    static int fill(InputStream in, byte[] buf) throws IOException {
        int at = 0;
        for (int n; at < buf.length && (n = in.read(buf, at, buf.length - at)) > 0; )
            at += n;
        return at;
    }

    /** every folder and file of `a` is in `b`, the files with the same bytes (`b` may hold more). A read error throws. */
    boolean covered(File a, File b) throws IOException {
        alive();
        if (isLink(a) || !b.exists())
            return false;
        if (a.isDirectory()) {
            if (!b.isDirectory())
                return false;
            for (File k : list(a))
                if (!covered(k, new File(b, k.getName())))
                    return false;
            return true;
        }
        if (!b.isFile() || a.length() != b.length())
            return false;
        try (InputStream x = new FileInputStream(a); InputStream y = new FileInputStream(b)) {
            byte[] p = new byte[1 << 18], q = new byte[1 << 18];
            for (;;) {
                alive();
                int n = fill(x, p), m = fill(y, q);
                if (n != m || !Arrays.equals(p, q)) // what is behind the end is the same too: both hold the block before
                    return false;
                if (n == 0)
                    return true;
                done += n;
            }
        }
    }

    static void deleteAll(File f) {
        File[] kids = isLink(f) ? null : f.listFiles();
        if (kids != null)
            for (File k : kids)
                deleteAll(k);
        //noinspection ResultOfMethodCallIgnored
        f.delete();
    }

    static void rename(File from, File to) throws IOException {
        if (there(to))
            throw new IOException(to.getName() + " is in the way");
        if (!from.renameTo(to))
            throw new IOException("can't rename " + from.getName());
        syncDir(to.getParentFile());
    }
}
