// [android] What only one game's app has in Java. A game with a part of its own names its folder in tools/games/<game>.json ("phone"
// "java"), with this class in it; the others are built with this one, which does nothing. As launcher/model/game_part.h in C++.
package io.github.batinium.sarecomp;

import android.app.Activity;
import android.content.Context;

final class GamePart {
    private GamePart() {}

    /** The launcher opens, before its library is loaded: what an older version of the app left is put where this one looks */
    static void firstStart(Activity a) {}

    /** The game starts, before its library is loaded and after the launcher's own switches are set */
    static void prepareGame(Activity a) {}

    /** A command of the game's own launcher part (launcher::android::gameTool), off the UI thread: the answer as JSON */
    static String tool(Context c, String[] args) {
        return "";
    }
}
