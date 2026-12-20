// [android] What the on-screen buttons press in a vehicle while Triggers as pedals (pad.pedals) is on. Plain Java, no
// Android: tools/android_driving_check.py runs it on the PC's JVM.
//
// The on-screen pad has the PS2's buttons and their PS2 meanings. The game's side (src/game/vcs_input.cpp, kControls
// "Driving") takes the touch pad as an Xbox pad with its driving layout: RT / LT the pedals, LB / RB the look, A the handbrake,
// X the radio. Each button is turned into the one that does there what it does on the PS2. src/ios/ios_touch.mm has the same table.
package io.github.batinium.vcsrecomp;

final class TouchDriving {
    // TouchControls' bits (a View, so not for the JVM check)
    static final int CROSS = 1, SQUARE = 1 << 2, L1 = 1 << 8, R1 = 1 << 9, L2 = 1 << 14, R2 = 1 << 15;

    private TouchDriving() {}

    static int pedalPad(int b) {
        int out = b & ~(CROSS | SQUARE | L1 | R1 | L2 | R2);
        if ((b & CROSS) != 0)
            out |= R2; // accelerate
        if ((b & SQUARE) != 0)
            out |= L2; // brake / reverse
        if ((b & L1) != 0)
            out |= SQUARE; // the radio
        if ((b & R1) != 0)
            out |= CROSS; // the handbrake
        if ((b & L2) != 0)
            out |= L1; // look left
        if ((b & R2) != 0)
            out |= R1; // look right
        return out;
    }
}
