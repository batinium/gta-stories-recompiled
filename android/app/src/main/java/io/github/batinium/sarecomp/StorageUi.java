// [android] Settings > Device > Mod storage: the dialog that chooses the phone or an SD card for the mods, the one that stays up
// while they move (nothing else can be started then), and the questions at start: the card is gone, or one with mods is back.
// StorageChoice does the work. Plain English like DeviceUi.
package io.github.batinium.sarecomp;

import android.app.Activity;
import android.app.AlertDialog;
import android.os.Handler;
import android.os.Looper;
import android.view.WindowManager;

import java.util.ArrayList;
import java.util.List;

final class StorageUi {
    private static final String DECLINED = "card_declined";
    private static boolean askedMissing; // in this run of the launcher
    private final Activity a;
    private final Handler ui = new Handler(Looper.getMainLooper());
    private AlertDialog open; // ours, one at a time

    StorageUi(Activity activity) {
        a = activity;
    }

    private AlertDialog.Builder dialog(String title) {
        return new AlertDialog.Builder(a, android.R.style.Theme_DeviceDefault_Dialog_Alert).setTitle(title);
    }

    private void show(AlertDialog.Builder b) {
        if (open != null)
            open.dismiss();
        open = a.isFinishing() || a.isDestroyed() ? null : b.show();
    }

    private void say(String text) {
        show(dialog("Mod storage").setMessage(text).setPositiveButton("OK", null));
    }

    private static String mods(int n) {
        return n == 1 ? "1 mod" : n + " mods";
    }

    /** On every return to the launcher */
    void check() {
        if (StorageChoice.busy() || StorageChoice.finishStopped(a)) {
            waitForIt();
            return;
        }
        String done = StorageChoice.takeResult();
        if (done != null && !done.isEmpty()) {
            say(done);
            return;
        }
        StorageMove.State now = StorageChoice.state(a);
        if (now == StorageMove.State.CARD_MISSING) {
            if (!askedMissing)
                show(dialog("SD card not found")
                        .setMessage("Your mods are on the SD card, and it is not in the phone. The game starts without them.\n\nPut the card "
                                + "back, or use the phone for new mods. The ones on the card stay there.")
                        .setPositiveButton("Use the phone", (d, w) -> start(null))
                        .setNegativeButton("Wait for the card", null));
            askedMissing = true;
            return;
        }
        askedMissing = false;
        if (now != StorageMove.State.PHONE || open != null && open.isShowing())
            return;
        for (StorageChoice.Volume v : StorageChoice.cards(a)) {
            int n = StorageMove.countMods(v.mods());
            if (n > 0 && !a.getPreferences(Activity.MODE_PRIVATE).getString(DECLINED, "").equals(v.dir.getPath())) {
                confirm(v, "There are mods on the SD card", n);
                return;
            }
        }
    }

    /** the question before a move to a card, with what it means; `there`: mods the card holds already */
    private void confirm(StorageChoice.Volume v, String title, int there) {
        String text = there > 0
                ? mods(there) + " on " + v.label + ". Use them? The mods you have now are added to them on the card. Nothing is "
                        + "overwritten: a mod that differs in the two places is kept twice."
                : "The mods move to " + v.label + ". Keep the card in the phone.";
        show(dialog(title)
                .setMessage(text + "\n\nSaves stay on the phone. When you remove the app, Android also deletes its folder on the card, "
                        + "with the mods in it.")
                .setPositiveButton(there > 0 ? "Use the card" : "Move", (d, w) -> start(v))
                .setNegativeButton(there > 0 ? "Not now" : "Cancel", (d, w) -> {
                    if (there > 0)
                        a.getPreferences(Activity.MODE_PRIVATE).edit().putString(DECLINED, v.dir.getPath()).apply();
                }));
    }

    private void start(StorageChoice.Volume to) {
        String why = StorageChoice.problem(a, to);
        if (!why.isEmpty()) {
            say(why);
            return;
        }
        a.getPreferences(Activity.MODE_PRIVATE).edit().remove(DECLINED).apply();
        if (StorageChoice.move(a, to))
            waitForIt();
    }

    /** up until the job is over: it takes the touches and the keys, so no install and no start can come in between */
    private void waitForIt() {
        show(dialog("Moving the mods").setMessage("Getting ready...").setCancelable(false).setNegativeButton("Cancel", null));
        final AlertDialog mine = open;
        if (mine == null)
            return;
        if (mine.getWindow() != null)
            mine.getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        mine.getButton(AlertDialog.BUTTON_NEGATIVE).setOnClickListener(v -> StorageChoice.cancel()); // stays up until it has stopped
        ui.post(new Runnable() {
            @Override
            public void run() {
                if (a.isDestroyed() || !mine.isShowing())
                    return;
                if (StorageChoice.busy()) {
                    String p = StorageChoice.progress();
                    mine.setMessage((p.isEmpty() ? "Getting ready..." : p)
                            + "\n\nKeep the app open and the card in. If it stops halfway, no mod is lost.");
                    ui.postDelayed(this, 300);
                    return;
                }
                mine.dismiss();
                check(); // its result, then the questions
                ModsFolder.sync(a); // it waited
            }
        });
    }

    /** the chooser: the phone, and each card that is in, with its free room */
    void choose() {
        if (StorageChoice.busy()) {
            waitForIt();
            return;
        }
        StorageMove.State now = StorageChoice.state(a);
        List<StorageChoice.Volume> cards = StorageChoice.cards(a);
        if (cards.isEmpty() && now == StorageMove.State.PHONE) {
            say("No SD card found. With one in the phone, the mods can be kept on it. Saves and settings always stay on the phone.");
            return;
        }
        List<String> names = new ArrayList<>();
        names.add("Phone" + (now == StorageMove.State.PHONE ? " (now)" : ""));
        for (StorageChoice.Volume v : cards) {
            int n = StorageMove.countMods(v.mods());
            names.add(v.label + " (" + (StorageChoice.isCurrent(a, v) ? "now, " : "") + ModImport.sizeText(v.dir.getUsableSpace()) + " free"
                    + (n > 0 ? ", " + mods(n) : "") + ")");
        }
        show(dialog("Where to keep the mods").setNegativeButton("Back", null).setItems(names.toArray(new String[0]), (d, which) -> {
            if (which == 0) {
                if (now != StorageMove.State.PHONE)
                    start(null);
            } else if (!StorageChoice.isCurrent(a, cards.get(which - 1))) {
                confirm(cards.get(which - 1), "Move the mods to the SD card?", StorageMove.countMods(cards.get(which - 1).mods()));
            }
        }));
    }
}
