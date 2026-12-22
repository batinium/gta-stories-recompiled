// [android] The achievements' one HTTPS request (docs/ACHIEVEMENTS.md "The network"; src/android/https_android.cpp is the C++ end,
// src/util/https.h the contract). Only the bytes of ONE request: the checks (host list, https only, redirects) are the shared C++
// code's. HttpsURLConnection checks the certificate and the host name with the system's trust store, and nothing here can turn that
// off. No redirect is followed, no cache, no cookies. Called off the UI thread and never from the game thread. A form body can hold
// a password: it goes to the socket and nowhere else (no log, no file); the caller wipes its copy.
package io.github.batinium.sarecomp;

import java.io.ByteArrayOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.SocketTimeoutException;
import java.net.URL;
import java.net.UnknownHostException;
import javax.net.ssl.SSLException;

final class AchievementsHttp {
    private AchievementsHttp() {}

    /** Called once from the activity's Java thread: the native side keeps this class (a native thread cannot find app classes). */
    static void init() {
        nativeInit();
    }

    private static native void nativeInit();

    /**
     * One request. The answer is "S\nlocation\n" + body bytes where S is the HTTP status, or "E<kind>\n\n" with kind
     * N (no network), T (timeout), S (TLS: certificate or host name refused), L (answer over maxBytes), F (anything else).
     */
    static byte[] request(String method, String address, String userAgent, String accept, byte[] form, int timeoutMs, int maxBytes) {
        HttpURLConnection c = null;
        try {
            c = (HttpURLConnection) new URL(address).openConnection();
            c.setInstanceFollowRedirects(false);
            c.setConnectTimeout(timeoutMs);
            c.setReadTimeout(timeoutMs);
            c.setUseCaches(false);
            c.setRequestMethod(method);
            c.setRequestProperty("User-Agent", userAgent);
            if (accept != null && !accept.isEmpty())
                c.setRequestProperty("Accept", accept);
            if (form != null && form.length > 0) {
                c.setDoOutput(true);
                c.setFixedLengthStreamingMode(form.length);
                c.setRequestProperty("Content-Type", "application/x-www-form-urlencoded");
                try (OutputStream out = c.getOutputStream()) {
                    out.write(form);
                }
            }
            final int status = c.getResponseCode();
            String location = c.getHeaderField("Location");
            InputStream in = status >= 400 ? c.getErrorStream() : (status >= 300 && status < 400 ? null : c.getInputStream());
            ByteArrayOutputStream out = new ByteArrayOutputStream();
            out.write((status + "\n" + (location == null ? "" : location.replace('\n', ' ')) + "\n").getBytes("UTF-8"));
            if (in != null) {
                try (InputStream s = in) {
                    byte[] buf = new byte[8192];
                    int total = 0;
                    for (int n; (n = s.read(buf)) > 0; ) {
                        total += n;
                        if (total > maxBytes)
                            return error('L');
                        out.write(buf, 0, n);
                    }
                }
            }
            return out.toByteArray();
        } catch (SocketTimeoutException e) {
            return error('T');
        } catch (SSLException e) {
            return error('S');
        } catch (UnknownHostException e) {
            return error('N');
        } catch (java.io.IOException e) {
            return error('N');
        } catch (Exception | OutOfMemoryError e) {
            return error('F');
        } finally {
            if (c != null)
                c.disconnect();
        }
    }

    private static byte[] error(char kind) {
        return ("E" + kind + "\n\n").getBytes();
    }
}
