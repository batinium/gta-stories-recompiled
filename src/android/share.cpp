// [android] See platform/share.h. The share sheet is Java's (ShareHelper); the game's native side asks its activity,
// its shareFiles, which is a shim of a few lines. In the platform library (sa_platform, Android only).
#include <SDL3/SDL_system.h>
#include <jni.h>

#include <cstdio>
#include <string>
#include <vector>

namespace sa_android
{
    // How many files the sheet was opened for (0: it could not be opened). Any thread.
    int shareFiles(const std::vector<std::string> &paths, const char *mime, const char *title)
    {
        JNIEnv *env = static_cast<JNIEnv *>(SDL_GetAndroidJNIEnv());
        jobject activity = static_cast<jobject>(SDL_GetAndroidActivity());
        if (!env || !activity)
        {
            std::fprintf(stderr, "[share] no activity to ask\n");
            return 0;
        }
        int offered = 0;
        jclass cls = env->GetObjectClass(activity);
        jmethodID method = cls ? env->GetMethodID(cls, "shareFiles", "([Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)I") : nullptr;
        if (method)
        {
            jclass stringClass = env->FindClass("java/lang/String");
            jobjectArray array = env->NewObjectArray(static_cast<jsize>(paths.size()), stringClass, nullptr);
            for (size_t i = 0; i < paths.size(); ++i)
            {
                jstring s = env->NewStringUTF(paths[i].c_str());
                env->SetObjectArrayElement(array, static_cast<jsize>(i), s);
                env->DeleteLocalRef(s);
            }
            jstring m = env->NewStringUTF(mime ? mime : "*/*"), t = env->NewStringUTF(title ? title : "");
            offered = env->CallIntMethod(activity, method, array, m, t);
            env->DeleteLocalRef(m);
            env->DeleteLocalRef(t);
            env->DeleteLocalRef(array);
            env->DeleteLocalRef(stringClass);
        }
        else
            std::fprintf(stderr, "[share] the activity has no shareFiles\n");
        if (env->ExceptionCheck())
        {
            env->ExceptionDescribe();
            env->ExceptionClear();
            offered = 0;
        }
        if (cls)
            env->DeleteLocalRef(cls);
        env->DeleteLocalRef(activity);
        return offered;
    }

    // The sheet for a short text (the activity's shareText); false: it could not be opened. Any thread.
    bool openTextSheet(const std::string &text, const char *title)
    {
        JNIEnv *env = static_cast<JNIEnv *>(SDL_GetAndroidJNIEnv());
        jobject activity = static_cast<jobject>(SDL_GetAndroidActivity());
        if (!env || !activity)
            return false;
        bool shown = false;
        jclass cls = env->GetObjectClass(activity);
        if (jmethodID method = cls ? env->GetMethodID(cls, "shareText", "(Ljava/lang/String;Ljava/lang/String;)Z") : nullptr)
        {
            jstring s = env->NewStringUTF(text.c_str()), t = env->NewStringUTF(title ? title : "");
            shown = env->CallBooleanMethod(activity, method, s, t) == JNI_TRUE;
            env->DeleteLocalRef(s);
            env->DeleteLocalRef(t);
        }
        if (env->ExceptionCheck())
        {
            env->ExceptionDescribe();
            env->ExceptionClear();
            shown = false;
        }
        if (cls)
            env->DeleteLocalRef(cls);
        env->DeleteLocalRef(activity);
        return shown;
    }
}
