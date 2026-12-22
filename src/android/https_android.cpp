// [android] See https_android.h. Thin: every decision (hosts, https only, redirects, limits, the password's life) is the shared
// code's (src/util/https.cpp, src/core/achievements/); this file only moves one request into AchievementsHttp.request and
// one buffer into TokenVault. The calling thread is a worker (never the game thread): SDL attaches it to the VM.
#include "android/https_android.h"

#include "core/achievements/store.h"
#include "util/https.h"

#include <SDL3/SDL.h>
#include <jni.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <utility>
#include <string>
#include <thread>

namespace
{
    jclass g_http = nullptr;  // AchievementsHttp (global reference, made on a Java thread: the only place app classes are found)
    jclass g_vault = nullptr; // TokenVault

    JNIEnv *jniEnv() { return static_cast<JNIEnv *>(SDL_GetAndroidJNIEnv()); }

    struct Frame // references made inside a call are dropped at its end
    {
        JNIEnv *e;
        explicit Frame(JNIEnv *e) : e(e) { e->PushLocalFrame(16); }
        ~Frame() { e->PopLocalFrame(nullptr); }
    };

    bool javaFailed(JNIEnv *e)
    {
        if (!e->ExceptionCheck())
            return false;
        e->ExceptionClear(); // never printed: an exception text could name the request
        return true;
    }

    jbyteArray toJava(JNIEnv *e, const std::string &s)
    {
        jbyteArray a = e->NewByteArray(static_cast<jsize>(s.size()));
        if (a && !s.empty())
            e->SetByteArrayRegion(a, 0, static_cast<jsize>(s.size()), reinterpret_cast<const jbyte *>(s.data()));
        return a;
    }

    bool fromJava(JNIEnv *e, jbyteArray a, std::string &out)
    {
        if (!a)
            return false;
        const jsize n = e->GetArrayLength(a);
        out.assign(static_cast<size_t>(n), '\0');
        if (n > 0)
            e->GetByteArrayRegion(a, 0, n, reinterpret_cast<jbyte *>(&out[0]));
        return true;
    }

    sa_https::Error errorOf(char kind)
    {
        switch (kind)
        {
        case 'N': return sa_https::Error::NoNetwork;
        case 'T': return sa_https::Error::Timeout;
        case 'S': return sa_https::Error::Tls;
        case 'L': return sa_https::Error::TooLarge;
        default: return sa_https::Error::Failed;
        }
    }

    // ONE request, redirects not followed. The Java call blocks; it runs on a helper thread so that a cancel (the game closing)
    // returns at once and the call is left to end by its own timeout.
    sa_https::Response performJava(const sa_https::Request &q, const std::atomic<bool> *cancel)
    {
        sa_https::Response r;
        r.error = sa_https::Error::NoNetwork;
        if (!g_http)
            return r;
        struct Shared
        {
            std::atomic<bool> done{false};
            sa_https::Response answer;
        };
        auto shared = std::make_shared<Shared>();
        shared->answer.error = sa_https::Error::Failed;
        const sa_https::Request copy = q;
        std::thread([shared, copy]() {
            JNIEnv *e = jniEnv();
            if (e)
            {
                Frame frame(e);
                static jmethodID m = e->GetStaticMethodID(g_http, "request", "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;[BII)[B");
                std::string method = copy.method, url = copy.url, ua = copy.userAgent, accept = copy.accept;
                jstring jm = e->NewStringUTF(method.c_str()), ju = e->NewStringUTF(url.c_str()), jua = e->NewStringUTF(ua.c_str()),
                        ja = e->NewStringUTF(accept.c_str());
                jbyteArray form = copy.formBody.empty() ? nullptr : toJava(e, copy.formBody);
                jbyteArray res = m && !javaFailed(e) ? static_cast<jbyteArray>(e->CallStaticObjectMethod(g_http, m, jm, ju, jua, ja, form, copy.timeoutSeconds * 1000,
                                                                                                    static_cast<jint>(copy.maxBytes))) : nullptr;
                const bool threw = javaFailed(e);
                if (form) // the password's copy in the Java array: overwritten before it is released
                {
                    const jsize n = e->GetArrayLength(form);
                    std::string zeros(static_cast<size_t>(n), '\0');
                    e->SetByteArrayRegion(form, 0, n, reinterpret_cast<const jbyte *>(zeros.data()));
                }
                std::string raw;
                if (!threw && fromJava(e, res, raw))
                {
                    const size_t a = raw.find('\n'), b = a == std::string::npos ? a : raw.find('\n', a + 1);
                    if (b != std::string::npos)
                    {
                        const std::string head = raw.substr(0, a);
                        if (!head.empty() && head[0] == 'E')
                            shared->answer.error = head.size() > 1 ? errorOf(head[1]) : sa_https::Error::Failed;
                        else
                        {
                            shared->answer.status = std::atoi(head.c_str());
                            shared->answer.location = raw.substr(a + 1, b - a - 1);
                            shared->answer.body = raw.substr(b + 1);
                            shared->answer.error = sa_https::Error::None;
                        }
                    }
                }
            }
            shared->done = true;
        }).detach();
        while (!shared->done)
        {
            if (cancel && cancel->load())
            {
                r.error = sa_https::Error::Cancelled;
                return r;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        return shared->answer;
    }

    bool vault(const char *name, const std::string &in, std::string &out)
    {
        JNIEnv *e = jniEnv();
        if (!e || !g_vault)
            return false;
        Frame frame(e);
        jmethodID m = e->GetStaticMethodID(g_vault, name, "([B)[B");
        if (!m || javaFailed(e))
            return false;
        jbyteArray arg = toJava(e, in);
        jbyteArray res = static_cast<jbyteArray>(e->CallStaticObjectMethod(g_vault, m, arg));
        if (javaFailed(e))
            return false;
        return fromJava(e, res, out);
    }
}

namespace sa_android_https
{
    bool installed() { return g_http != nullptr && g_vault != nullptr; }

    void installForGame()
    {
        if (!installBackends()) // no request is made by this; without it the achievements cannot reach a server
            std::fprintf(stderr, "[android] achievements: no HTTPS backend (AchievementsHttp.init did not run)\n");
    }

    bool installBackends()
    {
        if (!installed())
            return false;
        sa_https::setTransport(performJava);
        core::ach::Sealer s;
        s.seal = [](const std::string &plain, std::string &sealed) { return vault("seal", plain, sealed); };
        s.unseal = [](const std::string &sealed, std::string &plain) { return vault("unseal", sealed, plain); };
        core::ach::setSealer(std::move(s));
        return true;
    }
}

#ifdef SA_ANDROID_HTTPS_LAUNCHER
// the launcher's library (libsa_launcher.so): its own entry, so the game's AchievementsHttp.nativeInit is never found in it
extern "C" JNIEXPORT void JNICALL Java_io_github_batinium_sarecomp_LauncherBridge_nativeHttpsInit(JNIEnv *e, jclass, jclass http, jclass vault)
{
    g_http = static_cast<jclass>(e->NewGlobalRef(http));
    g_vault = static_cast<jclass>(e->NewGlobalRef(vault));
}
#else
extern "C" JNIEXPORT void JNICALL Java_io_github_batinium_sarecomp_AchievementsHttp_nativeInit(JNIEnv *e, jclass cls)
{
    g_http = static_cast<jclass>(e->NewGlobalRef(cls));
    jclass vault = e->FindClass("io/github/batinium/sarecomp/TokenVault"); // found here: this is a Java thread
    if (vault)
        g_vault = static_cast<jclass>(e->NewGlobalRef(vault));
    else
        e->ExceptionClear();
}
#endif
