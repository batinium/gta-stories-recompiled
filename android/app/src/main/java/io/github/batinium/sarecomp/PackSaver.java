// [android] "Save a copy" of the installed game pack (the launcher's Game pack step, launcher/model/pack_status.h Saver): the
// pack folder's pack.json and library as one .sapack in the phone's Downloads, through MediaStore (no permission on Android
// 10 and later). The same zip tools/device_pack.py write_pack makes, so "Choose the pack" reads it. The library is checked
// against pack.json's SHA-256 while it is read: a damaged pack is never saved as a good one.
package io.github.batinium.sarecomp;

import android.content.ContentResolver;
import android.content.ContentValues;
import android.content.Context;
import android.database.Cursor;
import android.net.Uri;
import android.os.Environment;
import android.provider.MediaStore;
import android.util.Log;

import java.io.BufferedOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.security.MessageDigest;
import java.util.zip.Deflater;
import java.util.zip.ZipEntry;
import java.util.zip.ZipOutputStream;

final class PackSaver {
    private static final String TAG = "sa-pack";

    private PackSaver() {}

    /** The saved file's name in Downloads ("" = not saved; the log says why). Slow: never on the UI thread. */
    static String save(Context c, String packDir, String library, String sha256, String name) {
        ContentResolver resolver = c.getContentResolver();
        Uri uri = null;
        try {
            ContentValues values = new ContentValues();
            values.put(MediaStore.MediaColumns.DISPLAY_NAME, name);
            values.put(MediaStore.MediaColumns.MIME_TYPE, "application/octet-stream"); // the name keeps its .sapack
            values.put(MediaStore.MediaColumns.RELATIVE_PATH, Environment.DIRECTORY_DOWNLOADS);
            values.put(MediaStore.MediaColumns.IS_PENDING, 1); // other apps see it when it is whole
            uri = resolver.insert(MediaStore.Downloads.EXTERNAL_CONTENT_URI, values);
            if (uri == null)
                throw new IOException("no place in Downloads");
            try (OutputStream raw = resolver.openOutputStream(uri, "w")) {
                if (raw == null)
                    throw new IOException("the new file could not be opened");
                write(new BufferedOutputStream(raw, 1 << 16), new File(packDir), library, sha256);
            }
            ContentValues done = new ContentValues();
            done.put(MediaStore.MediaColumns.IS_PENDING, 0);
            resolver.update(uri, done, null, null);
            return shownName(resolver, uri, name);
        } catch (Exception e) { // no space, a provider that refuses, a damaged pack: nothing half is left
            Log.w(TAG, "the pack was not saved: " + e);
            if (uri != null)
                try {
                    resolver.delete(uri, null, null);
                } catch (RuntimeException ignored) {
                    Log.w(TAG, "the unfinished copy could not be removed");
                }
            return "";
        }
    }

    private static void write(OutputStream out, File dir, String library, String sha256) throws Exception {
        try (ZipOutputStream zip = new ZipOutputStream(out)) {
            zip.setLevel(Deflater.BEST_SPEED);
            add(zip, new File(dir, "pack.json"), "pack.json");
            String got = add(zip, new File(dir, library), library);
            if (!got.equalsIgnoreCase(sha256))
                throw new IOException("the installed library is damaged");
        }
    }

    /** One file into the zip; its SHA-256 */
    private static String add(ZipOutputStream zip, File file, String name) throws Exception {
        MessageDigest sha = MessageDigest.getInstance("SHA-256");
        zip.putNextEntry(new ZipEntry(name));
        byte[] buf = new byte[1 << 16];
        try (InputStream in = new FileInputStream(file)) {
            for (int n; (n = in.read(buf)) > 0; ) {
                sha.update(buf, 0, n);
                zip.write(buf, 0, n);
            }
        }
        zip.closeEntry();
        StringBuilder hex = new StringBuilder();
        for (byte b : sha.digest())
            hex.append(Character.forDigit((b >> 4) & 15, 16)).append(Character.forDigit(b & 15, 16));
        return hex.toString();
    }

    /** The name the system gave it: a second copy becomes "... (1).sapack" */
    private static String shownName(ContentResolver resolver, Uri uri, String otherwise) {
        try (Cursor q = resolver.query(uri, new String[]{MediaStore.MediaColumns.DISPLAY_NAME}, null, null, null)) {
            if (q != null && q.moveToFirst() && q.getString(0) != null)
                return q.getString(0);
        } catch (RuntimeException ignored) {
            Log.i(TAG, "the saved copy's name is not known");
        }
        return otherwise;
    }
}
