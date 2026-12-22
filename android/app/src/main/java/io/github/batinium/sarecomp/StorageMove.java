// [android] Moving the installed mods between the phone and an SD card, or from card to card, without losing a file. Plain Java (no
// Android class), so every step is stopped and started again on a computer's JVM (StorageMoveCheck, python3 tools/android.py
// storage-check). StorageChoice gives it the folders, StorageUi the words.
//
// Names in the data folder (files/userdata), each one whole whenever it exists under its name:
//   mods              the mods, or a symbolic link to <card>/mods
//   .mods-new         the checked copy that is about to become mods (card -> phone)
//   mods.old          the phone's mods while the link takes their name (phone -> card)
//   .mods-drop        a text file: the card folder whose copy goes once the mods are elsewhere
// and on either side, to be deleted at any time:
//   .mods-copy.part, .mods-whole.part   a copy under way
//   .mods-trash       checked twins, being deleted
// A rename is the only way into mods, mods.old and .mods-new, and only a folder whose every file was read back and compared byte by
// byte is ever renamed to .mods-trash. quick() puts a stopped move right with renames alone (before anything looks at mods);
// finish() does what has to read files.
package io.github.batinium.sarecomp;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.util.HashSet;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.Set;

class StorageMove extends FileTree {
    static final String PART = ".mods-copy.part", WHOLE = ".mods-whole.part", TRASH = ".mods-trash";
    /** left free on the target besides the data */
    static final long MARGIN = 256L << 20;

    enum State { PHONE, CARD, CARD_MISSING }

    final File data, mods, old, fresh, drop;

    StorageMove(File dataDir) {
        data = dataDir;
        mods = new File(data, "mods");
        old = new File(data, "mods.old");
        fresh = new File(data, ".mods-new");
        drop = new File(data, ".mods-drop");
    }

    /** a file that is there while a move runs, for the game's process (and after one that was killed, until the launcher has finished it) */
    static File marker(File dataDir) {
        return new File(dataDir, ".mods-moving");
    }

    // ---- looking -----------------------------------------------------------------------------------------------------------------

    State state() {
        return !isLink(mods) ? State.PHONE : mods.isDirectory() ? State.CARD : State.CARD_MISSING;
    }

    /** the folder the link names ("" when the mods are on the phone) */
    String linkTarget() {
        try {
            return isLink(mods) ? Files.readSymbolicLink(mods.toPath()).toString() : "";
        } catch (IOException e) {
            return "";
        }
    }

    /** mod folders in it, for the dialogs */
    static int countMods(File f) {
        File[] kids = f.listFiles();
        int n = 0;
        if (kids != null)
            for (File k : kids)
                if (!k.getName().startsWith(".") && !k.getName().equals("_install") && k.isDirectory() && holdsFiles(k))
                    n++;
        return n;
    }

    /** a checked twin goes: out of sight in one step, then file by file */
    private void discard(File f) throws IOException {
        File t = new File(f.getParentFile(), TRASH);
        deleteAll(t);
        step("before the twin goes");
        if (!there(t) && f.renameTo(t)) {
            step("twin set aside");
            deleteAll(t);
        }
    }

    /** _install (waiting archives) and modloader hold items of their own; everything else at the top is one item */
    private static boolean group(File f) {
        String n = f.getName();
        return (n.equals("_install") || n.equalsIgnoreCase("modloader")) && f.isDirectory() && !isLink(f);
    }

    /**
     * The name for an item that is in `dir` already, different: "Name (2)". A file keeps its ending; one at the top (modmanager.ini
     * and the like) gets a dot in front, so it is kept and never read as a mod.
     */
    private static File besideNo(File dir, File item, boolean top, int no) {
        String n = item.getName();
        boolean file = !item.isDirectory();
        int dot = file ? n.lastIndexOf('.') : -1;
        String stem = dot > 0 ? n.substring(0, dot) : n, end = dot > 0 ? n.substring(dot) : "";
        return new File(dir, (top && file && !n.startsWith(".") ? "." : "") + stem + " (" + no + ")" + end);
    }

    /** the twin of `item` in `dir`, under its own name or one of besideNo's; null: none has the same files */
    private File twinIn(File item, File dir, boolean top) throws IOException {
        File b = new File(dir, item.getName());
        for (int i = 2; there(b); b = besideNo(dir, item, top, i++))
            if (covered(item, b))
                return b;
        return null;
    }

    /** every item of `from` is in `to`, under its name or the one bring() gave it */
    private boolean hasTwins(File from, File to, boolean top) throws IOException {
        for (File item : list(from))
            if (group(item) ? !hasTwins(item, new File(to, item.getName()), false) : twinIn(item, to, top) == null)
                return false;
        return true;
    }

    /**
     * Everything of `from` gets a twin in `to`; what `to` has already stays as it is, and an item that differs comes next to it under
     * another name. Each item is copied to `tmp` (beside `to`) and renamed in when whole. The pairs go into `twins`.
     */
    private void bring(File from, File to, boolean top, File tmp, Map<File, File> twins, Set<File> placed) throws IOException {
        for (File item : list(from)) {
            File at = new File(to, item.getName());
            if (group(item)) {
                if (!at.isDirectory() && !at.mkdir())
                    throw new IOException("can't make the folder " + item.getName());
                bring(item, at, false, tmp, twins, placed);
                continue;
            }
            if (there(at)) {
                File twin = twinIn(item, to, top); // the same mod, or one brought by a move that was stopped
                if (twin != null) {
                    twins.put(item, twin);
                    continue;
                }
                for (int i = 2; there(at); ++i)
                    at = besideNo(to, item, top, i);
            }
            deleteAll(tmp);
            copyTree(item, tmp);
            rename(tmp, at);
            placed.add(at);
            twins.put(item, at);
            step("item placed");
        }
    }

    /** bring, then read everything back; on any failure what was brought goes again and `from` is untouched */
    private void bringChecked(File from, File to, File tmp) throws IOException {
        Map<File, File> twins = new LinkedHashMap<>();
        Set<File> placed = new HashSet<>();
        try {
            bring(from, to, true, tmp, twins, placed);
            step("copied");
            for (Map.Entry<File, File> e : twins.entrySet())
                if (!covered(e.getKey(), e.getValue()))
                    throw new IOException("the copy of " + e.getKey().getName() + " reads back differently");
            syncDir(to);
            step("checked");
        } catch (IOException e) {
            deleteAll(tmp);
            for (File f : placed)
                deleteAll(f);
            throw e;
        }
    }

    // ---- the moves ---------------------------------------------------------------------------------------------------------------

    private void start(File from) throws IOException {
        if (there(old) || there(fresh))
            throw new IOException("an earlier move is not finished: end the app and open it again");
        done = 0;
        total = measure(from)[1] * 2; // copied once, read back once
    }

    /** The mods go to `<cardDir>/mods`, from the phone or from another card. Throws with nothing lost; the source is whole then. */
    void toCard(File cardDir) throws IOException {
        State s = state();
        if (s == State.CARD_MISSING)
            throw new IOException("the card with the mods is not there");
        File from = s == State.CARD ? new File(linkTarget()) : mods, to = new File(cardDir, "mods");
        if (s == State.CARD && from.getCanonicalFile().equals(to.getCanonicalFile()))
            return;
        start(from);
        String bad = refusedName(from);
        if (bad != null)
            throw new IOException("the card can't keep the name \"" + bad + "\"");
        File tmp = new File(cardDir, PART);
        if (holdsFiles(to)) {
            bringChecked(from, to, tmp);
        } else {
            File whole = new File(cardDir, WHOLE);
            bringWhole(from, whole, tmp);
            deleteAll(to);
            rename(whole, to);
        }
        step("on the card");
        Path link = mods.toPath(), target = to.getAbsoluteFile().toPath();
        if (s == State.PHONE) {
            rename(mods, old);
            step("the phone's aside");
            try {
                Files.createSymbolicLink(link, target);
                if (!mods.isDirectory() || mods.listFiles() == null)
                    throw new IOException("the card can't be read through the link");
            } catch (IOException | RuntimeException e) {
                if (isLink(mods))
                    Files.delete(link);
                rename(old, mods);
                throw e;
            }
            syncDir(data);
            step("linked");
            discard(old);
        } else {
            writeDrop(from);
            step("drop noted");
            Path next = new File(data, ".mods-link").toPath();
            Files.deleteIfExists(next);
            Files.createSymbolicLink(next, target);
            Files.move(next, link, StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING);
            syncDir(data);
            step("linked");
            discard(from);
            Files.deleteIfExists(drop.toPath());
        }
        step("end");
    }

    /** bringChecked into a new folder `whole`, which goes again when that fails */
    private void bringWhole(File from, File whole, File tmp) throws IOException {
        deleteAll(whole);
        try {
            if (!whole.mkdirs())
                throw new IOException("can't write there");
            bringChecked(from, whole, tmp);
        } catch (IOException e) {
            deleteAll(whole);
            throw e;
        }
    }

    /** The mods go to the phone. With the card gone: the link goes and an empty folder comes; the card keeps what it has. */
    void toPhone() throws IOException {
        State s = state();
        if (s == State.PHONE)
            return;
        if (s == State.CARD_MISSING) {
            Files.delete(mods.toPath());
            step("link gone");
            if (!mods.mkdirs())
                throw new IOException("can't make the folder");
            return;
        }
        File from = new File(linkTarget());
        start(from);
        File whole = new File(data, WHOLE);
        bringWhole(from, whole, new File(data, PART));
        writeDrop(from);
        step("drop noted");
        rename(whole, fresh);
        step("fresh ready");
        Files.delete(mods.toPath());
        step("link gone");
        rename(fresh, mods);
        step("on the phone");
        discard(from);
        Files.deleteIfExists(drop.toPath());
        step("end");
    }

    private void writeDrop(File f) throws IOException {
        try (FileOutputStream out = new FileOutputStream(drop)) {
            out.write(f.getPath().getBytes(StandardCharsets.UTF_8));
            out.getFD().sync();
        }
    }

    // ---- after a stop ------------------------------------------------------------------------------------------------------------

    /** Renames only: `mods` is there again, whole, before anything makes an empty one. First thing at every start. */
    void quick() {
        try {
            if (there(fresh)) { // checked, and only the switch was missing
                if (isLink(mods))
                    Files.delete(mods.toPath());
                takeBack(fresh);
            }
            if (there(old) && state() != State.CARD) { // the link never came, or its card is gone: the phone's are whole
                if (isLink(mods))
                    Files.delete(mods.toPath());
                takeBack(old);
            }
        } catch (IOException ignored) {
            // tried again at the next start; nothing was deleted
        }
    }

    private void takeBack(File whole) throws IOException {
        if (there(mods) && !holdsFiles(mods))
            deleteAll(mods); // an empty folder somebody made meanwhile
        if (!there(mods))
            rename(whole, mods);
    }

    private static final String[] LEFT = {PART, WHOLE, TRASH};

    /** is there something for finish() */
    boolean unfinished(List<File> cardDirs) {
        if (marker(data).exists() || there(old) || there(fresh) || there(drop) && dropFolder().isDirectory())
            return true;
        for (String n : LEFT) {
            if (there(new File(data, n)))
                return true;
            for (File c : cardDirs)
                if (there(new File(c, n)))
                    return true;
        }
        return false;
    }

    private File dropFolder() {
        try {
            return new File(new String(Files.readAllBytes(drop.toPath()), StandardCharsets.UTF_8));
        } catch (IOException e) {
            return new File(data, ".none");
        }
    }

    /** What a stopped move left, with the files compared before anything goes. Slow (reads them all): not on the UI thread. */
    void finish(List<File> cardDirs) throws IOException {
        quick();
        for (String n : LEFT) {
            deleteAll(new File(data, n));
            for (File c : cardDirs)
                deleteAll(new File(c, n));
        }
        for (File spare : new File[] {old, fresh}) {
            if (!there(spare))
                continue;
            done = 0;
            total = measure(spare)[1];
            if (state() != State.CARD) { // two real folders with files (a move alone never leaves them): together, nothing overwritten
                bringChecked(spare, mods, new File(data, PART));
                discard(spare);
            } else if (hasTwins(spare, mods, true)) { // linked, the phone's not deleted yet
                discard(spare);
            } else { // the card reads differently from what was written to it: the phone's count, the card keeps its own
                Files.delete(mods.toPath());
                rename(spare, mods);
            }
        }
        File leave = dropFolder();
        if (there(drop) && leave.isDirectory() && state() != State.CARD_MISSING) {
            if (!leave.getCanonicalFile().equals(mods.getCanonicalFile())) {
                done = 0;
                total = measure(leave)[1];
                if (hasTwins(leave, mods, true))
                    discard(leave);
            }
            Files.deleteIfExists(drop.toPath()); // not the same: it stays on the card and is offered there
        }
    }
}
