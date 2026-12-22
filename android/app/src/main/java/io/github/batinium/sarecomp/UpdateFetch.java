// [android] The update check's one HTTPS GET (docs/ANDROID.md "Update check"; launcher/model/phone_hooks.h UpdateHooks). Only the
// bytes: which URL, how often and what the answer means are the shared C++ code's (src/util/update_check.h). Sends nothing
// personal: the URL, the generic User-Agent and an Accept header. No cookies, no account, no installed version. Never on the
// UI thread. No redirect is followed to another host (GitHub answers api.github.com directly), and only https.
package io.github.batinium.sarecomp;

import java.io.ByteArrayOutputStream;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.nio.charset.StandardCharsets;

final class UpdateFetch {
    private UpdateFetch() {}

    private static final int TIMEOUT_MS = 4000;     // connect and read, as the desktop's 4 seconds
    private static final int MAX_BYTES = 512 * 1024; // a release list is a few KB; more is not the release JSON
    private static final int MAX_REDIRECTS = 2;

    /** "status\nbody"; "" for no answer (offline, a timeout, a body over the cap, a URL that is not https). */
    static String get(String address, String userAgent, String accept) {
        try {
            URL url = new URL(address);
            final String host = url.getHost();
            for (int hop = 0; hop <= MAX_REDIRECTS; hop++) {
                if (!"https".equals(url.getProtocol()) || !host.equals(url.getHost()))
                    return "";
                HttpURLConnection c = (HttpURLConnection) url.openConnection();
                try {
                    c.setInstanceFollowRedirects(false);
                    c.setConnectTimeout(TIMEOUT_MS);
                    c.setReadTimeout(TIMEOUT_MS);
                    c.setUseCaches(false);
                    c.setRequestMethod("GET");
                    c.setRequestProperty("User-Agent", userAgent);
                    c.setRequestProperty("Accept", accept);
                    final int status = c.getResponseCode();
                    if (status >= 300 && status < 400) {
                        String next = c.getHeaderField("Location");
                        if (next == null)
                            return "";
                        url = new URL(url, next);
                        continue;
                    }
                    InputStream in = status >= 400 ? c.getErrorStream() : c.getInputStream();
                    return status + "\n" + (in == null ? "" : read(in));
                } finally {
                    c.disconnect();
                }
            }
        } catch (Exception | OutOfMemoryError e) {
            // offline, timed out, a bad answer: the same to the caller
        }
        return "";
    }

    private static String read(InputStream in) throws java.io.IOException {
        try (InputStream s = in) {
            ByteArrayOutputStream out = new ByteArrayOutputStream();
            byte[] buf = new byte[8192];
            for (int n; (n = s.read(buf)) > 0; ) {
                out.write(buf, 0, n);
                if (out.size() > MAX_BYTES)
                    throw new java.io.IOException("too large");
            }
            return new String(out.toByteArray(), StandardCharsets.UTF_8);
        }
    }
}
