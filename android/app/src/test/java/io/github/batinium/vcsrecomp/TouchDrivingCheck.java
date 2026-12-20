// [android] JVM check of TouchDriving.java (tools/android_driving_check.py): the on-screen buttons through the table and the
// game's default driving layout (src/game/vcs_input.cpp) come out as the PS2 button that was pressed, for every combination.
package io.github.batinium.vcsrecomp;

public final class TouchDrivingCheck {
    private static final int[] BITS = {TouchDriving.CROSS, TouchDriving.SQUARE, TouchDriving.L1, TouchDriving.R1, TouchDriving.L2,
            TouchDriving.R2};

    /** vcs_input.cpp with the pedals: RT Cross, LT Square, LB L2, RB R2, A R1, X L1 */
    private static int game(int pad) {
        int out = 0;
        if ((pad & TouchDriving.R2) != 0) out |= TouchDriving.CROSS;
        if ((pad & TouchDriving.L2) != 0) out |= TouchDriving.SQUARE;
        if ((pad & TouchDriving.L1) != 0) out |= TouchDriving.L2;
        if ((pad & TouchDriving.R1) != 0) out |= TouchDriving.R2;
        if ((pad & TouchDriving.CROSS) != 0) out |= TouchDriving.R1;
        if ((pad & TouchDriving.SQUARE) != 0) out |= TouchDriving.L1;
        return out;
    }

    public static void main(String[] args) {
        int failed = 0, other = 1 << 1 | 1 << 3 | 1 << 5 | 1 << 12; // Circle, Triangle, Start, Left
        for (int i = 0; i < 1 << BITS.length; i++) {
            int b = 0;
            for (int k = 0; k < BITS.length; k++)
                if ((i & 1 << k) != 0)
                    b |= BITS[k];
            if (game(TouchDriving.pedalPad(b)) != b || TouchDriving.pedalPad(b | other) != (TouchDriving.pedalPad(b) | other)) {
                System.out.println("[FAIL] buttons " + Integer.toHexString(b) + " -> " + Integer.toHexString(game(TouchDriving.pedalPad(b))));
                failed++;
            }
        }
        System.out.println("touch driving: 64 combinations, " + failed + " failed");
        System.exit(failed == 0 ? 0 : 1);
    }
}
