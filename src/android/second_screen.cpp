// [android] The second display of a two-screen handheld: SecondScreen.java's Presentation window and its display listener on
// one side, platform/second_screen.h on the other (docs/ANDROID.md "A second screen"). In the platform library.
#include "platform/second_screen.h"

#include <SDL3/SDL_system.h>
#include <android/native_window_jni.h>
#include <jni.h>

#include <cstdio>

namespace
{
    // The game's main thread asks for the window or puts it away: SAActivity.secondScreen posts it to Java's UI thread
    void showPanel(bool on)
    {
        JNIEnv *env = static_cast<JNIEnv *>(SDL_GetAndroidJNIEnv());
        jobject activity = static_cast<jobject>(SDL_GetAndroidActivity());
        if (!env || !activity)
            return;
        jclass cls = env->GetObjectClass(activity);
        jmethodID method = cls ? env->GetMethodID(cls, "secondScreen", "(Z)V") : nullptr;
        if (method)
            env->CallVoidMethod(activity, method, static_cast<jboolean>(on));
        if (env->ExceptionCheck())
        {
            env->ExceptionDescribe();
            env->ExceptionClear();
        }
        if (cls)
            env->DeleteLocalRef(cls);
        env->DeleteLocalRef(activity);
    }

    void releasePanelWindow(void *window) { ANativeWindow_release(static_cast<ANativeWindow *>(window)); }
}

namespace sa_android
{
    void installSecondScreen() { platform::second::setHost({&showPanel, &releasePanelWindow}); }
}

extern "C"
{
    JNIEXPORT void JNICALL Java_io_github_batinium_sarecomp_SecondScreen_nativeDisplay(JNIEnv *, jclass, jboolean present, jboolean builtIn,
                                                                                       jint width, jint height, jfloat dpi)
    {
        platform::second::Display d;
        d.present = present && width > 0 && height > 0;
        d.builtIn = builtIn;
        d.width = width, d.height = height, d.dpi = dpi;
        platform::second::setDisplay(d);
    }

    // `surface` null: it goes away when this returns (the renderer lets go of it first; 300 ms at most, then the system's
    // abandoned surface answers the renderer's next call with an error, which takes the same way out)
    JNIEXPORT void JNICALL Java_io_github_batinium_sarecomp_SecondScreen_nativeSurface(JNIEnv *env, jclass, jobject surface, jint width,
                                                                                       jint height, jfloat dpi)
    {
        ANativeWindow *window = surface ? ANativeWindow_fromSurface(env, surface) : nullptr;
        if (window && width > 0 && height > 0)
            platform::second::surfaceReady(window, width, height, dpi);
        else
        {
            if (window)
                ANativeWindow_release(window);
            platform::second::surfaceGone(300);
        }
    }

    JNIEXPORT void JNICALL Java_io_github_batinium_sarecomp_SecondScreen_nativeTouch(JNIEnv *, jclass, jint phase, jint finger, jfloat x,
                                                                                     jfloat y)
    {
        platform::second::touch(phase, static_cast<uint64_t>(finger) + 1, x, y);
    }
}
