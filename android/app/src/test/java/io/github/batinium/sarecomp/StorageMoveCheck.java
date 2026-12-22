// [android] StorageMove on a computer's JVM: every move stopped at every step (a killed app) and started again, the card pulled out
// at every step and put back, a card that reads back other bytes, a full one, names a card refuses, two places with mods.
// The rule checked each time: no file's contents are ever gone from everywhere, and after a restart the mods folder is whole.
//   python3 tools/android.py storage-check [FOLDER ON ANOTHER DISK for the card]
package io.github.batinium.sarecomp;

import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Collections;
import java.util.List;
import java.util.TreeSet;

final class StorageMoveCheck {
    private static int failed, checks, every = 1;
    private static File root, cardRoot;

    private static void check(boolean ok, String what) {
        ++checks;
        if (!ok) {
            ++failed;
            System.out.println("FAIL " + what);
        }
    }

    private static final class Killed extends Error {}

    /** stops at step number `at`: 0 never. `pull`: the card goes instead, and the move meets the error itself */
    private static final class Mover extends StorageMove {
        final int at;
        final File pull;
        int steps;
        String where = "";

        Mover(File data, int at, File pull) {
            super(data);
            this.at = at;
            this.pull = pull;
        }

        @Override
        void step(String name) {
            if (++steps != at)
                return;
            where = name;
            if (pull == null)
                throw new Killed();
            check(pull.renameTo(new File(pull.getPath() + ".out")), "card pulled");
        }
    }

    private static void write(File f, String text) throws IOException {
        f.getParentFile().mkdirs();
        Files.write(f.toPath(), text.getBytes(StandardCharsets.UTF_8));
        f.setLastModified(1600000001000L);
    }

    private static final String[] MODS = {"modmanager.ini", "Car/car.dff", "Car/sub/car.txd", "Cj/cj.dff", "_install/new.zip", "modloader/a/a.dff"};

    private static void phoneMods(File mods, String tag) throws IOException {
        for (String m : MODS)
            write(new File(mods, m), tag + " " + m + String.join("", Collections.nCopies(3000, m)));
        new File(mods, "Car/empty").mkdirs();
    }

    private static void collect(File f, TreeSet<String> out) throws IOException {
        File[] kids = StorageMove.isLink(f) ? null : f.listFiles();
        if (kids == null && f.isFile() && !f.getName().equals(".mods-drop"))
            out.add(new String(Files.readAllBytes(f.toPath()), StandardCharsets.UTF_8));
        if (kids != null)
            for (File k : kids)
                collect(k, out);
    }

    private static TreeSet<String> contents(File... dirs) throws IOException {
        TreeSet<String> s = new TreeSet<>();
        for (File d : dirs)
            collect(d, s);
        return s;
    }

    private File data, cardA, cardB;

    private void fresh() throws IOException {
        StorageMove.deleteAll(root);
        StorageMove.deleteAll(cardRoot);
        data = new File(root, "userdata");
        cardA = new File(cardRoot, "A/files");
        cardB = new File(cardRoot, "B/files");
        data.mkdirs();
        cardA.mkdirs();
        cardB.mkdirs();
    }

    private List<File> cards() {
        List<File> l = new ArrayList<>();
        for (File c : new File[] {cardA, cardB})
            if (c.isDirectory())
                l.add(c);
        return l;
    }

    /** a start of the launcher: what it does first, and then */
    private void restart() throws IOException {
        StorageMove m = new StorageMove(data);
        m.quick();
        if (!StorageMove.isLink(m.mods))
            new File(m.mods, "_install").mkdirs(); // ModsFolder.ensureFolders
        if (m.unfinished(cards()))
            m.finish(cards());
        check(!new StorageMove(data).unfinished(cards()), "nothing is left to finish");
    }

    private interface Move {
        void run(StorageMove m) throws IOException;
    }

    private interface Setup {
        void run() throws IOException;
    }

    /** the files seen through mods (the link followed) */
    private TreeSet<String> seen() throws IOException {
        File m = new File(data, "mods");
        return contents(StorageMove.isLink(m) ? m.getCanonicalFile() : m);
    }

    private void everyStep(String name, Setup setup, Move move) throws IOException {
        for (int pulled = 0; pulled < 2; ++pulled)
            for (int at = 1; ; at += every) {
                fresh();
                setup.run();
                TreeSet<String> all = contents(data, cardA, cardB), mine = seen();
                File card = cardA.getParentFile();
                Mover m = new Mover(data, at, pulled == 1 ? card : null);
                try {
                    move.run(m);
                } catch (Killed | IOException expected) {
                    // as on the phone: the process is gone, or the dialog says it did not work
                }
                if (m.where.isEmpty())
                    break; // past the last step
                String what = name + (pulled == 1 ? ", card pulled at " : ", killed at ") + at + " (" + m.where + ")";
                File out = new File(card.getPath() + ".out");
                check(contents(data, cardA, cardB, out).containsAll(all), what + ": nothing lost");
                if (pulled == 1) { // a start with the card out, and one with it back
                    restart();
                    check(contents(data, cardA, cardB, out).containsAll(all), what + ": nothing lost after a start without the card");
                    check(new StorageMove(data).state() == StorageMove.State.CARD_MISSING || seen().containsAll(mine), what + ": the mods or the notice");
                    check(out.renameTo(card), "card back");
                }
                restart();
                check(contents(data, cardA, cardB).containsAll(all), what + ": nothing lost after the restart");
                check(seen().containsAll(mine), what + ": the mods are whole after the restart");
                restart();
                try { // and it can be done again
                    move.run(new StorageMove(data));
                } catch (IOException e) {
                    check(false, what + ": again: " + e.getMessage());
                }
                check(contents(data, cardA, cardB).containsAll(all) && seen().containsAll(mine), what + ": whole after doing it again");
                check(!new StorageMove(data).unfinished(cards()), what + ": no leftovers");
            }
    }

    private void refused(String what, Move move, String reason) throws IOException {
        TreeSet<String> before = contents(data, cardA);
        String why = null;
        try {
            move.run(new StorageMove(data));
        } catch (IOException e) {
            why = e.getMessage();
        }
        check(why != null && why.contains(reason), what + " is refused: " + why);
        check(contents(data, cardA).equals(before) && !new StorageMove(data).unfinished(cards()), what + ": nothing changed");
    }

    private void run() throws IOException {
        Setup onPhone = () -> phoneMods(new File(data, "mods"), "p");
        Setup onA = () -> {
            onPhone.run();
            new StorageMove(data).toCard(cardA);
        };
        everyStep("phone to card", onPhone, m -> m.toCard(cardA));
        everyStep("card to phone", onA, StorageMove::toPhone);
        everyStep("card to card", onA, m -> m.toCard(cardB));
        everyStep("phone to a card with mods", () -> {
            phoneMods(new File(cardA, "mods"), "c");
            write(new File(cardA, "mods/Cj/cj.dff"), "same");
            onPhone.run();
            write(new File(data, "mods/Cj/cj.dff"), "same");
        }, m -> m.toCard(cardA));

        fresh();
        onA.run();
        check(new StorageMove(data).state() == StorageMove.State.CARD && !new File(data, "mods.old").exists(), "on the card, no copy left");
        check(new File(data, "mods/Car/empty").isDirectory(), "empty folders go along");
        check(Math.abs(new File(data, "mods/Car/car.dff").lastModified() - 1600000001000L) <= 2000, "the file's time goes along");
        // used without the card, then the card is back: both places hold mods
        File out = new File(cardRoot, "A.out");
        check(cardA.getParentFile().renameTo(out), "card out");
        check(new StorageMove(data).state() == StorageMove.State.CARD_MISSING, "a card that is gone is seen");
        restart();
        check(new StorageMove(data).state() == StorageMove.State.CARD_MISSING, "and waited for");
        new StorageMove(data).toPhone();
        write(new File(data, "mods/Car/car.dff"), "another car");
        write(new File(data, "mods/modmanager.ini"), "another order");
        write(new File(data, "mods/Bike/bike.dff"), "a bike");
        check(out.renameTo(cardA.getParentFile()), "card back");
        TreeSet<String> all = contents(data, cardA);
        new StorageMove(data).toCard(cardA);
        check(contents(data, cardA).equals(all), "both places together: every file of both");
        check(new File(data, "mods/Car (2)/car.dff").isFile() && new File(data, "mods/Bike/bike.dff").isFile(), "the one that differs is kept twice");
        check(new File(data, "mods/.modmanager (2).ini").isFile(), "a settings file is kept aside");

        // a card that keeps other bytes than it was given, of the same size
        fresh();
        onPhone.run();
        all = contents(data);
        String why = "";
        try {
            new StorageMove(data) {
                @Override
                void dropCache(File f) {
                    if (f.getName().equals("car.txd"))
                        try {
                            byte[] b = Files.readAllBytes(f.toPath());
                            b[b.length / 2] ^= 1;
                            Files.write(f.toPath(), b);
                        } catch (IOException e) {
                            throw new IllegalStateException(e);
                        }
                }
            }.toCard(cardA);
        } catch (IOException e) {
            why = e.getMessage();
        }
        check(why.contains("reads back differently"), "a bad card is found: " + why);
        check(seen().equals(all) && contents(cardA).isEmpty(), "and the phone's mods stay, the card is clean");

        // cancelled halfway
        Mover c = new Mover(data, 0, null);
        c.cancelled = true;
        try {
            c.toCard(cardA);
            check(false, "cancelled");
        } catch (IOException e) {
            check(seen().equals(all) && contents(cardA).isEmpty(), "cancelled: as before");
        }

        // names
        write(new File(data, "mods/Car/what?.txd"), "q");
        refused("a name with ?", m -> m.toCard(cardA), "what?.txd");
        new File(data, "mods/Car/what?.txd").delete();
        File lower = new File(data, "mods/Car/CAR.DFF");
        if (!lower.exists()) { // a disk that tells capitals apart
            write(lower, "other capitals");
            refused("two names in other capitals", m -> m.toCard(cardA), "Car/");
            lower.delete();
        }
        Files.createSymbolicLink(new File(data, "mods/Car/link").toPath(), new File(data, "mods/Cj").toPath());
        refused("a link among the mods", m -> m.toCard(cardA), "link");
        check(new File(data, "mods/Cj/cj.dff").isFile(), "and what it names is there");

        // the game made an empty folder between the two renames
        fresh();
        onPhone.run();
        all = seen();
        new File(data, "mods").renameTo(new File(data, "mods.old"));
        new File(data, "mods/_install").mkdirs();
        restart();
        check(seen().equals(all), "an empty folder in the way does not hide the mods");
        // and one with a new mod in it
        new File(data, "mods").renameTo(new File(data, "mods.old"));
        write(new File(data, "mods/New/new.dff"), "new");
        restart();
        all.add("new");
        check(seen().equals(all), "a new mod there is kept with them");
    }

    public static void main(String[] args) throws IOException {
        File tmp = Files.createTempDirectory("storage-move").toFile();
        root = new File(tmp, "phone");
        cardRoot = args.length > 0 ? new File(args[0], "storage-move-check") : new File(tmp, "cards");
        cardRoot.mkdirs();
        if (!cardRoot.isDirectory())
            throw new IOException("no folder " + cardRoot);
        every = args.length > 0 ? 7 : 1; // a disk image syncs slowly: some of the steps
        try {
            new StorageMoveCheck().run();
        } finally {
            StorageMove.deleteAll(tmp);
            StorageMove.deleteAll(cardRoot);
        }
        System.out.println(failed == 0 ? "storage move: " + checks + " checks passed" : "storage move: " + failed + " of " + checks + " FAILED");
        System.exit(failed == 0 ? 0 : 1);
    }
}
