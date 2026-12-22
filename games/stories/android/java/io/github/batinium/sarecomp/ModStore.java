// [android] GTA Stories' mods on the phone: the commands of games/stories/tools/mods.py that its Mods page uses, with the same answers
// (JSON) and the same storage: <data>/mods/<id>/ (manifest.json, source/ = a copy of every file that was chosen, read by the game there,
// inside a .zip or .vcm too, files/ = only what it cannot reach there) and mods/active.txt, which the game's loader applies at its next
// start (games/stories/vcs/vcs_mods.cpp; it writes mods/applied.txt back). ModFormats reads the PC mods.
//
// A new mod is always copied. One that the app before read where it is ("storage": "in_place") still works: places.txt has its
// documents, GamePart opens them, and here it can be turned into a copy or, when its file is gone, given the file again.
package io.github.batinium.sarecomp;

import android.content.Context;
import android.content.UriPermission;
import android.net.Uri;
import android.util.Log;

import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.ArrayList;
import java.util.Collections;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;

final class ModStore {
    private final Context context;
    private final String game;
    private final File data, dir;
    private final List<Mod> mods = new ArrayList<>(); // in load order: first added first

    private static final class Mod {
        JSONObject manifest;
        String id, original = "ok"; // in place: ok / missing (no access, gone) / changed (another size)
        final List<ModFormats.Entry> entries = new ArrayList<>();

        boolean on() {
            return manifest.optBoolean("enabled", true);
        }

        boolean inPlace() {
            return "in_place".equals(manifest.optString("storage"));
        }

        JSONArray list(String key) {
            JSONArray a = manifest.optJSONArray(key);
            return a != null ? a : new JSONArray();
        }
    }

    ModStore(Context context, String game, File data) {
        this.context = context;
        this.game = game;
        this.data = data;
        dir = new File(data, "mods");
    }

    /** The answer: mods.py's, or {"error": code, "message": text} */
    String run(String[] args) {
        JSONObject out;
        try {
            out = new JSONObject();
            try (InputStream in = context.getAssets().open("mod_slots.txt")) {
                ModFormats.loadSlots(new String(ModStoreJson.read(in), StandardCharsets.UTF_8));
            }
            ModFormats.useGame(game);
            load();
            command(args, out);
            out.put("result", "ok").put("command", args[3]);
        } catch (ModFormats.FormatException e) {
            out = error("mod_files", e.getMessage());
        } catch (IOException | JSONException | RuntimeException e) {
            Log.w("sa", "[mods] " + args[3], e);
            out = error("mod_error", String.valueOf(e.getMessage()));
        }
        if (args[3].equals("import") || args[3].equals("relocate"))
            GpuDrivers.deleteTree(new File(context.getCacheDir(), "picked")); // the launcher's copy of what was chosen
        return out.toString();
    }

    private static JSONObject error(String code, String message) {
        return new JSONObject(Map.of("error", code, "message", message));
    }

    private void command(String[] args, JSONObject out) throws IOException, JSONException, ModFormats.FormatException {
        String what = args[3], id = args.length > 4 ? args[4] : "";
        switch (what) {
            case "list": list(out); return;
            case "import": out.put("mod", new JSONObject().put("name", add(ModStoreJson.files(args, 4)))); break;
            case "music": addMusic(new File(id)); return;
            case "loader": switchLoader(id.equals("on")); break;
            case "enable":
            case "disable":
                mod(id).manifest.put("enabled", what.equals("enable"));
                save(mod(id));
                break;
            case "remove": {
                Mod m = mod(id);
                out.put("removed", id).put("name", m.manifest.optString("name"));
                mods.remove(m);
                writeActive(); // first: it never names a deleted file
                GpuDrivers.deleteTree(new File(dir, id));
                release(m);
                return;
            }
            case "relocate": copyIn(mod(id), ModStoreJson.files(args, 5)); break;
            case "store": copyIn(mod(id), new ArrayList<>()); break;
            case "retarget": retarget(mod(id), entry(mod(id), args[5]), Integer.parseInt(args[6])); break;
            case "prefer": prefer(mod(id), entry(mod(id), args[5])); break;
            default: return; // cleanup: nothing is ever left half done
        }
        writeActive();
    }

    private Mod mod(String id) throws ModFormats.FormatException {
        for (Mod m : mods)
            if (m.id.equals(id))
                return m;
        throw new ModFormats.FormatException("That mod is not there any more.");
    }

    private static ModFormats.Entry entry(Mod m, String index) {
        return m.entries.get(Integer.parseInt(index));
    }

    // ---- storage -----------------------------------------------------------------------------------------------------

    private void load() {
        File[] folders = dir.listFiles(File::isDirectory);
        for (File d : folders == null ? new File[0] : folders)
            try {
                Mod m = new Mod();
                m.manifest = new JSONObject(new String(Files.readAllBytes(new File(d, "manifest.json").toPath()), StandardCharsets.UTF_8));
                m.id = m.manifest.getString("id");
                JSONArray es = m.manifest.getJSONArray("entries");
                for (int i = 0; i < es.length(); i++)
                    m.entries.add(ModStoreJson.entry(es.getJSONObject(i)));
                m.original = original(m);
                mods.add(m);
            } catch (IOException | JSONException e) {
                Log.w("sa", "[mods] skipping " + d.getName() + ": " + e.getMessage());
            }
        Collections.sort(mods, (a, b) -> Long.compare(a.manifest.optLong("imported"), b.manifest.optLong("imported")));
    }

    private void save(Mod m) throws IOException, JSONException {
        JSONArray es = new JSONArray();
        for (ModFormats.Entry e : m.entries)
            es.put(ModStoreJson.of(e));
        m.manifest.put("entries", es);
        File d = new File(dir, m.id);
        d.mkdirs();
        ModStoreJson.write(new File(d, "manifest.json"), m.manifest.toString(2));
    }

    private boolean loaderOn() {
        return !new File(dir, "loader_off").exists();
    }

    private void switchLoader(boolean on) throws IOException {
        dir.mkdirs();
        File off = new File(dir, "loader_off");
        if (on)
            off.delete();
        else
            Files.write(off.toPath(), new byte[0]);
    }

    /** mods/active.txt: the lines of the mods that are on, in load order, without the entries left out; places.txt with it */
    private void writeActive() throws IOException {
        StringBuilder b = new StringBuilder("# written by the mod manager (the launcher's Mods); the game reads it at start\n"), places = new StringBuilder();
        int lines = 0;
        for (Mod m : mods) {
            if (!m.on())
                continue;
            StringBuilder part = new StringBuilder();
            for (ModFormats.Entry e : m.entries) {
                String d = e.off ? null : ModFormats.directive(e);
                if (d == null)
                    continue;
                for (String k : new String[] {"file", "dff", "txd", "mdl", "xtx", "outfits"})
                    if (e.fields.containsKey(k) && !e.fields.get(k).isEmpty())
                        d = d.replace(k + "=" + e.fields.get(k), k + "=" + fileValue(m, e.fields.get(k)));
                part.append(d).append('\n');
                lines++;
            }
            for (int i = 0; m.inPlace() && part.length() > 0 && i < m.list("sources").length(); i++) {
                String handle = ModFormats.place(m.id, i); // the game skips the whole mod when one of them can't be opened
                part.insert(0, "needs file=" + handle + "\n");
                places.append(handle.substring("place:".length())).append(' ').append(uri(m, i)).append('\n');
            }
            if (part.length() > 0)
                b.append("mod ").append(m.id).append(' ').append(m.manifest.optString("name").replaceAll("[\\r\\n]", " ")).append('\n').append(part);
        }
        ModStoreJson.writeOrDrop(new File(dir, "places.txt"), loaderOn() && places.length() > 0 ? places : null);
        ModStoreJson.writeOrDrop(new File(dir, "active.txt"), loaderOn() && lines > 0 ? b : null);
    }

    /** Where the game reads one of the mod's files: in its source, else in files/ */
    private static String fileValue(Mod m, String name) {
        String safe = ModStoreJson.safeName(name);
        JSONArray files = m.list("files"), sources = m.list("sources");
        for (int i = 0; i < files.length(); i++) {
            JSONObject f = files.optJSONObject(i), from = f != null && f.optString("name").equals(safe) ? f.optJSONObject("from") : null;
            for (int k = 0; from != null && k < sources.length(); k++)
                if (sources.optJSONObject(k).optString("name").equals(from.optString("source")))
                    return ModFormats.fileValue(m.id, m.inPlace(), from.optString("source"), k, from.optString("entry"), safe);
        }
        return ModFormats.fileValue(m.id, false, null, -1, null, safe);
    }

    // ---- the mods read where they are -----------------------------------------------------------------------------------

    private static String uri(Mod m, int source) {
        return m.list("sources").optJSONObject(source).optString("uri");
    }

    private String original(Mod m) {
        String state = "ok";
        for (int i = 0; m.inPlace() && i < m.list("sources").length(); i++) {
            boolean granted = false;
            for (UriPermission p : context.getContentResolver().getPersistedUriPermissions())
                granted |= p.isReadPermission() && p.getUri().toString().equals(uri(m, i));
            try (android.os.ParcelFileDescriptor fd = granted ? context.getContentResolver().openFileDescriptor(Uri.parse(uri(m, i)), "r") : null) {
                if (fd == null)
                    return "missing";
                long size = m.list("sources").optJSONObject(i).optLong("size", -1);
                if (fd.getStatSize() >= 0 && size >= 0 && fd.getStatSize() != size)
                    state = "changed";
            } catch (IOException | RuntimeException e) {
                return "missing";
            }
        }
        return state;
    }

    /** The files of a mod copied into the app: from `picked` (its file, found again) or from where they are */
    private void copyIn(Mod m, List<File> picked) throws IOException, JSONException, ModFormats.FormatException {
        Map<String, byte[]> found = new LinkedHashMap<>(); // by their contents
        for (File f : picked) {
            byte[] b = Files.readAllBytes(f.toPath());
            found.put(ModStoreJson.sha256(b), b);
        }
        File src = new File(new File(dir, m.id), "source");
        src.mkdirs();
        for (int i = 0; i < m.list("sources").length(); i++) {
            JSONObject s = m.list("sources").getJSONObject(i);
            byte[] b = found.get(s.optString("sha256"));
            if (b == null && !uri(m, i).isEmpty())
                try (InputStream in = context.getContentResolver().openInputStream(Uri.parse(uri(m, i)))) {
                    b = in == null ? null : ModStoreJson.read(in);
                } catch (IOException | RuntimeException e) {
                    b = null;
                }
            if (b == null || !ModStoreJson.sha256(b).equals(s.optString("sha256")))
                throw new ModFormats.FormatException(picked.isEmpty() ? s.optString("name") + " can't be read any more. Use \"Find it\"."
                        : "That is not the file this mod was made from (" + s.optString("name") + "). To use a newer one, add it as a new mod.");
            Files.write(new File(src, s.optString("name")).toPath(), b);
        }
        m.manifest.put("storage", "copy");
        save(m);
        writeActive(); // before the documents are let go
        release(m);
    }

    /** The read permissions of the mod's documents given back, unless another mod reads the same ones */
    private void release(Mod gone) {
        for (int i = 0; i < gone.list("sources").length(); i++) {
            String u = uri(gone, i);
            boolean used = u.isEmpty();
            for (Mod m : mods)
                for (int k = 0; m != gone && m.inPlace() && k < m.list("sources").length(); k++)
                    used |= uri(m, k).equals(u);
            if (!used)
                try {
                    context.getContentResolver().releasePersistableUriPermission(Uri.parse(u), android.content.Intent.FLAG_GRANT_READ_URI_PERMISSION);
                } catch (SecurityException ignored) { // it had none
                }
        }
    }

    // ---- adding ----------------------------------------------------------------------------------------------------------

    private String add(List<File> picked) throws IOException, JSONException, ModFormats.FormatException {
        List<String> names = new ArrayList<>();
        List<byte[]> bytes = new ArrayList<>();
        long total = 0;
        for (File f : picked) {
            if ((total += f.length()) > ModStoreJson.MAX_PICKED)
                throw new ModFormats.FormatException("These files are larger than " + (ModStoreJson.MAX_PICKED >> 20) + " MB together.");
            names.add(f.getName());
            bytes.add(Files.readAllBytes(f.toPath()));
        }
        if (names.isEmpty())
            throw new ModFormats.FormatException("There is no file in it.");
        String folder = picked.get(0).getParentFile().getName();
        ModFormats.Parsed p = names.size() == 1 ? ModFormats.read(names.get(0), bytes.get(0)) : ModFormats.readAll(folder, names, bytes);
        if (p.entries.isEmpty())
            throw new ModFormats.FormatException("Nothing in it that the game can use: no handling.cfg or weapon.dat line, no .dff model, no .gxt text."
                    + (p.notes.isEmpty() ? "" : "\n- " + String.join("\n- ", p.notes)));
        Mod m = new Mod();
        m.id = ModStoreJson.newId(dir, p.title);
        m.entries.addAll(p.entries);
        JSONArray sources = new JSONArray(), files = new JSONArray();
        File src = new File(new File(dir, m.id), "source");
        src.mkdirs();
        List<String> keys = new ArrayList<>();
        for (int i = 0; i < names.size(); i++) {
            String key = ModStoreJson.safeName(names.get(i));
            while (keys.contains(key))
                key = "_" + key;
            keys.add(key);
            Files.write(new File(src, key).toPath(), bytes.get(i));
            sources.put(ModStoreJson.info(key, bytes.get(i)));
        }
        Map<String, byte[]> read = new LinkedHashMap<>(p.files.models); // what the game reads: model files, whole text files
        read.putAll(p.files.gxt);
        for (Map.Entry<String, byte[]> f : read.entrySet()) {
            JSONObject info = ModStoreJson.info(ModStoreJson.safeName(f.getKey()), f.getValue());
            Integer from = p.files.picked.get(f.getKey());
            if (from != null && p.files.origin.containsKey(f.getKey())) {
                info.put("from", new JSONObject().put("source", keys.get(from)).put("entry", p.files.origin.get(f.getKey())));
            } else { // a .vcm inside a .zip: the game can't reach into it
                File own = new File(new File(dir, m.id), "files");
                own.mkdirs();
                Files.write(new File(own, ModStoreJson.safeName(f.getKey())).toPath(), f.getValue());
            }
            files.put(info);
        }
        m.manifest = new JSONObject().put("loader", 2).put("game", game).put("id", m.id).put("name", p.title).put("source", String.join(", ", names))
                .put("imported", System.currentTimeMillis()).put("enabled", true).put("storage", "copy").put("notes", new JSONArray(p.notes))
                .put("sources", sources).put("files", files);
        save(m);
        mods.add(m);
        return p.title;
    }

    /** A song for the game's own radio station (Audio > User tracks): <data>/music */
    private void addMusic(File song) throws IOException, ModFormats.FormatException {
        if (!song.getName().toLowerCase(Locale.ROOT).matches(".*\\.(mp3|ogg|flac|wav)"))
            throw new ModFormats.FormatException("That is not an .mp3, .ogg, .flac or .wav file.");
        File music = new File(data, "music");
        music.mkdirs();
        Files.copy(song.toPath(), new File(music, song.getName()).toPath(), java.nio.file.StandardCopyOption.REPLACE_EXISTING);
        GpuDrivers.deleteTree(new File(context.getCacheDir(), "picked"));
    }

    // ---- slots -------------------------------------------------------------------------------------------------------------

    private void retarget(Mod m, ModFormats.Entry e, int slot) throws IOException, JSONException, ModFormats.FormatException {
        e.target = e.kind.equals("model") && !ModFormats.vehicleEntry(e) ? ModFormats.weaponModel(slot) : slot;
        if (e.target < 0)
            throw new ModFormats.FormatException("That weapon has no model of its own.");
        e.match = "picked";
        save(m);
    }

    private void prefer(Mod winner, ModFormats.Entry e) throws IOException, JSONException {
        String key = ModStoreJson.slotKey(e);
        for (Mod m : mods) {
            for (ModFormats.Entry x : m.entries)
                if (key != null && key.equals(ModStoreJson.slotKey(x)))
                    x.off = x != e;
            save(m);
        }
    }

    // ---- the page's answer ---------------------------------------------------------------------------------------------------

    private void list(JSONObject out) throws IOException, JSONException {
        File applied = new File(dir, "applied.txt");
        List<String> lines = applied.isFile() ? Files.readAllLines(applied.toPath(), StandardCharsets.UTF_8) : new ArrayList<>();
        ModStoreJson page = new ModStoreJson(lines);
        for (Mod m : mods)
            page.add(m.manifest, m.id, m.entries, m.original, new File(dir, m.id), m.on(), m.inPlace());
        page.finish(out);
        out.put("game", game).put("folder", dir.getPath()).put("loader", loaderOn()).put("applied", lines.isEmpty() ? "" : lines.get(lines.size() - 1))
                .put("appliedTime", applied.lastModified() / 1000);
    }
}
