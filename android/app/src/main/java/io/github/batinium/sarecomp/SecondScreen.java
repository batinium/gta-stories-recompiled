// [android] The second display of a two-screen handheld (docs/ANDROID.md "A second screen"): watches the displays, tells the
// game's native side when there is one, and shows a window on it when the game asks (src/android/second_screen.cpp). What is
// drawn there is the game's. No second display: a listener that is never called, no window, no view, no thread.
package io.github.batinium.sarecomp;

import android.app.Activity;
import android.app.Presentation;
import android.graphics.Color;
import android.graphics.drawable.ColorDrawable;
import android.hardware.display.DisplayManager;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.util.DisplayMetrics;
import android.util.Log;
import android.view.Display;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.View;
import android.view.Window;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;

/** All of it on the UI thread. */
final class SecondScreen implements DisplayManager.DisplayListener {
    // A handheld's own second screen is small; a TV or a monitor is not (the Auto setting shows on the first kind only)
    private static final float BUILT_IN_INCHES = 8.5f;
    private static final int MAX_TRIES = 5; // windows the system closed by itself, until the displays change again

    private static native void nativeDisplay(boolean present, boolean builtIn, int width, int height, float dpi);
    private static native void nativeSurface(android.view.Surface surface, int width, int height, float dpi);
    private static native void nativeTouch(int phase, int finger, float x, float y);

    private final Activity activity;
    private final DisplayManager displays;
    private final Handler handler = new Handler(Looper.getMainLooper());
    private Panel panel;
    private boolean wanted, resumed, destroyed;
    private int refused = Display.INVALID_DISPLAY, tries;
    private String toldAs = "";

    SecondScreen(Activity activity) {
        this.activity = activity;
        displays = activity.getSystemService(DisplayManager.class);
        if (displays != null)
            displays.registerDisplayListener(this, handler);
    }

    void resume() {
        resumed = true;
        tries = 0;
        refused = Display.INVALID_DISPLAY;
        update();
    }

    /** Before SDL pauses the game: its renderer still runs and lets go of the surface at once */
    void pause() {
        resumed = false;
        close();
    }

    void destroy() {
        destroyed = true;
        resumed = false;
        handler.removeCallbacksAndMessages(null);
        if (displays != null)
            displays.unregisterDisplayListener(this);
        close();
    }

    /** The game wants its window there, or not (any thread) */
    void want(boolean on) {
        handler.post(() -> {
            wanted = on;
            update();
        });
    }

    @Override
    public void onDisplayAdded(int id) {
        changed(id);
    }

    @Override
    public void onDisplayRemoved(int id) {
        changed(id);
    }

    @Override
    public void onDisplayChanged(int id) { // also its state: a closed lid, sleep
        if (id != Display.DEFAULT_DISPLAY)
            changed(id);
    }

    private void changed(int id) {
        tries = 0;
        if (id == refused)
            refused = Display.INVALID_DISPLAY;
        update();
    }

    /** The display for the window: a presentation display first, else any other public one that is on; null: none */
    private Display find() {
        if (displays == null)
            return null;
        for (Display d : displays.getDisplays(DisplayManager.DISPLAY_CATEGORY_PRESENTATION))
            if (usable(d))
                return d;
        for (Display d : displays.getDisplays())
            if (usable(d))
                return d;
        return null;
    }

    @SuppressWarnings("deprecation")
    private boolean usable(Display d) {
        Display own = Build.VERSION.SDK_INT >= 30 ? activity.getDisplay() : activity.getWindowManager().getDefaultDisplay();
        int id = d.getDisplayId();
        return d.isValid() && id != Display.DEFAULT_DISPLAY && (own == null || id != own.getDisplayId()) && id != refused
                && d.getState() != Display.STATE_OFF && (d.getFlags() & Display.FLAG_PRIVATE) == 0;
    }

    @SuppressWarnings("deprecation")
    private static DisplayMetrics metrics(Display d) {
        DisplayMetrics m = new DisplayMetrics();
        d.getRealMetrics(m);
        return m;
    }

    private void update() {
        if (destroyed)
            return;
        Display d = resumed ? find() : null;
        if (resumed)
            tell(d);
        if (panel != null && (!wanted || d == null || panel.getDisplay().getDisplayId() != d.getDisplayId()))
            close();
        if (panel == null && wanted && d != null && tries < MAX_TRIES)
            open(d);
    }

    private void tell(Display d) {
        boolean builtIn = false;
        DisplayMetrics m = d != null ? metrics(d) : new DisplayMetrics();
        if (d != null && m.xdpi > 1f && m.ydpi > 1f)
            builtIn = Math.hypot(m.widthPixels / m.xdpi, m.heightPixels / m.ydpi) < BUILT_IN_INCHES;
        String as = d == null ? "" : d.getDisplayId() + " " + m.widthPixels + "x" + m.heightPixels + " " + m.densityDpi + " " + builtIn;
        if (as.equals(toldAs))
            return;
        toldAs = as;
        Log.i("sa", d != null ? "[screen2] display " + as + " dpi, \"" + d.getName() + "\", flags " + d.getFlags() : "[screen2] no second display");
        nativeDisplay(d != null, builtIn, m.widthPixels, m.heightPixels, m.densityDpi);
    }

    private void open(Display d) {
        try {
            panel = new Panel(d);
            panel.show();
        } catch (RuntimeException e) { // WindowManager.InvalidDisplayException: gone again, or not for other apps' windows
            Log.w("sa", "[screen2] no window on display " + d.getDisplayId() + ": " + e);
            panel = null;
            refused = d.getDisplayId();
            tell(find()); // without it: everything stays on the main screen, the setting's row goes
        }
    }

    private void close() {
        Panel p = panel;
        panel = null; // before dismiss: its listener must not open another
        if (p == null)
            return;
        try {
            p.dismiss(); // surfaceDestroyed runs in here
        } catch (RuntimeException e) {
            Log.w("sa", "[screen2] close: " + e);
        }
        p.gone();
    }

    private final class Panel extends Presentation implements SurfaceHolder.Callback {
        private boolean surface;

        Panel(Display d) {
            super(activity, d);
        }

        @Override
        protected void onCreate(android.os.Bundle state) {
            super.onCreate(state);
            Window w = getWindow();
            // never the focus: the gamepad, the keys and the soft keyboard stay with the game's own window
            w.addFlags(WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE | WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON
                    | WindowManager.LayoutParams.FLAG_LAYOUT_IN_SCREEN | WindowManager.LayoutParams.FLAG_LAYOUT_NO_LIMITS);
            w.setBackgroundDrawable(new ColorDrawable(Color.BLACK));
            SurfaceView view = new SurfaceView(getContext());
            view.getHolder().addCallback(this);
            view.setOnTouchListener((v, e) -> touch(e));
            setContentView(view);
            setCancelable(false);
            hideBars(w);
            setOnDismissListener(x -> { // not by close(): the system did it (the display changed its size, or went)
                if (panel == this) {
                    panel = null;
                    gone();
                    tries++;
                    handler.postDelayed(SecondScreen.this::update, 300);
                }
            });
        }

        @SuppressWarnings("deprecation")
        private void hideBars(Window w) {
            if (Build.VERSION.SDK_INT >= 30) {
                w.setDecorFitsSystemWindows(false);
                WindowInsetsController c = w.getDecorView().getWindowInsetsController();
                if (c != null)
                    c.hide(WindowInsets.Type.systemBars());
            } else
                w.getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_FULLSCREEN
                        | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY);
        }

        @Override
        public void surfaceCreated(SurfaceHolder h) {
        }

        @Override
        public void surfaceChanged(SurfaceHolder h, int format, int width, int height) {
            if (panel != this)
                return;
            surface = true;
            nativeSurface(h.getSurface(), width, height, metrics(getDisplay()).densityDpi);
        }

        @Override
        public void surfaceDestroyed(SurfaceHolder h) {
            gone();
        }

        void gone() {
            if (surface)
                nativeSurface(null, 0, 0, 0f);
            surface = false;
        }

        private boolean touch(MotionEvent e) {
            int action = e.getActionMasked(), i = e.getActionIndex();
            if (action == MotionEvent.ACTION_MOVE) {
                for (int k = 0; k < e.getPointerCount(); k++)
                    nativeTouch(1, e.getPointerId(k), e.getX(k), e.getY(k));
            } else if (action == MotionEvent.ACTION_DOWN || action == MotionEvent.ACTION_POINTER_DOWN) {
                nativeTouch(0, e.getPointerId(i), e.getX(i), e.getY(i));
            } else if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_POINTER_UP) {
                nativeTouch(2, e.getPointerId(i), e.getX(i), e.getY(i));
            } else if (action == MotionEvent.ACTION_CANCEL) {
                for (int k = 0; k < e.getPointerCount(); k++)
                    nativeTouch(3, e.getPointerId(k), e.getX(k), e.getY(k));
            }
            return true;
        }

        // a system that sends keys or sticks to the display last touched: they are the game's all the same
        @Override
        public boolean dispatchKeyEvent(KeyEvent e) {
            return activity.dispatchKeyEvent(e);
        }

        @Override
        public boolean dispatchGenericMotionEvent(MotionEvent e) {
            return activity.dispatchGenericMotionEvent(e);
        }
    }
}
