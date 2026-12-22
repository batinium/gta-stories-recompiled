// [android] ModStore's pieces: a mod's lines in its manifest and back, small file helpers, and the Mods page's answer, field by field
// as games/stories/tools/mods.py describe() and cmd_list() give it.
package io.github.batinium.sarecomp;

import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.security.GeneralSecurityException;
import java.security.MessageDigest;
import java.util.ArrayList;
import java.util.Iterator;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

final class ModStoreJson {
    static final long MAX_PICKED = 128L << 20;
    private static final Pattern STOCK = Pattern.compile("^\\S+ -> weapon (\\d+): (\\w+) (\\S+) \\(was (\\S+)\\)");
    private static final Pattern DONE = Pattern.compile("\\(was |values written|now served|^-> model \\d+: streaming");

    private final List<String> lines; // mods/applied.txt: what the game did at its last start
    private final Map<String, String> stock = new LinkedHashMap<>(); // "<weapon> <field>" -> the game's own value
    private final List<JSONObject> mods = new ArrayList<>(), entries = new ArrayList<>();
    private final Map<String, JSONObject> slots = new LinkedHashMap<>();
    private int enabled;

    ModStoreJson(List<String> lines) {
        this.lines = lines;
        for (String l : lines) {
            Matcher x = STOCK.matcher(l);
            if (x.find())
                stock.putIfAbsent(x.group(1) + " " + x.group(2), x.group(4));
        }
    }

    // ---- the manifest ---------------------------------------------------------------------------------------------------

    static ModFormats.Entry entry(JSONObject e) throws JSONException {
        ModFormats.Entry x = new ModFormats.Entry(e.getString("kind"), e.optString("pcName"), e.optString("dialect"), e.optString("line"), e.optString("source"));
        x.target = e.optInt("target", -1);
        x.match = e.optString("match", x.target >= 0 ? "picked" : "none");
        x.off = e.optBoolean("off", false);
        JSONObject f = e.getJSONObject("fields");
        for (Iterator<String> k = f.keys(); k.hasNext(); ) {
            String key = k.next();
            x.fields.put(key, f.getString(key));
        }
        JSONArray s = e.optJSONArray("skipped");
        for (int i = 0; s != null && i < s.length(); i++)
            x.skipped.add(s.getString(i));
        return x;
    }

    static JSONObject of(ModFormats.Entry e) throws JSONException {
        return new JSONObject().put("kind", e.kind).put("pcName", e.pcName).put("dialect", e.dialect).put("line", e.line).put("source", e.source)
                .put("target", e.target).put("targetName", ModFormats.targetName(e)).put("match", e.match).put("off", e.off)
                .put("fields", new JSONObject(e.fields)).put("skipped", new JSONArray(e.skipped));
    }

    // ---- slots -----------------------------------------------------------------------------------------------------------

    private static String family(ModFormats.Entry e) {
        return ModFormats.vehicleEntry(e) ? "vehicle" : e.kind.equals("weapon") || e.kind.equals("model") ? "weapon" : e.kind.equals("replace") ? "file" : "stream";
    }

    /** What an entry takes, null for nothing yet: two mods with the same are a conflict (a car's handling and its model are not) */
    static String slotKey(ModFormats.Entry e) {
        if (e.target < 0)
            return null;
        String family = family(e);
        if (family.equals("vehicle") || family.equals("weapon"))
            return family + (e.kind.equals("model") ? " looks " : e.kind.equals("colours") ? " paint " : " behaviour ") + e.target;
        return e.kind + " " + (e.fields.containsKey("disc") ? e.fields.get("disc") : String.valueOf(e.target));
    }

    private static String changes(String kind) {
        switch (kind) {
            case "handling": return "how it drives (handling.cfg line)";
            case "weapon": return "how it fires (weapon.dat line)";
            case "colours": return "its paint colours (carcols.dat line)";
            case "model": return "how it looks (.dff model + .txd textures)";
            case "replace": return "a whole game file";
            case "sound": return "how it sounds (an effect sound from an audio file)";
            case "anims": return "how he moves (an animation set made from your other Stories disc)";
            case "hero": return "who the player is (the other Stories game's hero, made from your disc)";
            default: return "model data";
        }
    }

    // ---- the page ---------------------------------------------------------------------------------------------------------

    /** The game's lines about one entry */
    private List<String> applied(ModFormats.Entry e, String mod) {
        List<String> out = new ArrayList<>();
        String t = e.target + "\\b", pattern;
        switch (e.target < 0 ? "" : e.kind) {
            case "handling": pattern = "\\(" + e.target + "\\):|handling for model " + t; break;
            case "weapon": pattern = "weapon (type )?" + t; break;
            case "model": pattern = "model " + t; break;
            case "stream": pattern = "(stream entry|streaming index) " + t; break;
            case "replace": pattern = Pattern.quote(e.fields.getOrDefault("disc", "?")); break;
            case "colours": pattern = "colours for model " + t; break;
            case "sound": pattern = ": sound .*" + Pattern.quote(e.fields.getOrDefault("file", "?")); break;
            case "anims":
            case "hero": pattern = ": " + e.kind + " "; break;
            default: return out;
        }
        Pattern p = Pattern.compile(pattern);
        for (String l : lines)
            if ((l.startsWith(mod + " ") || l.startsWith(mod + ":")) && p.matcher(l).find())
                out.add(l.substring(mod.length()).replaceFirst("^[: ]+", ""));
        return out;
    }

    void add(JSONObject manifest, String id, List<ModFormats.Entry> list, String original, File folder, boolean on, boolean inPlace) throws JSONException {
        JSONArray es = new JSONArray(), places = new JSONArray(), broken = new JSONArray(), sources = manifest.optJSONArray("sources");
        for (int i = 0; sources != null && i < sources.length(); i++) {
            String name = sources.getJSONObject(i).optString("name");
            places.put(name); // a document's address says nothing to a person
            if (inPlace && !original.equals("ok"))
                broken.put(name);
        }
        for (int i = 0; i < list.size(); i++) {
            ModFormats.Entry e = list.get(i);
            ModFormats.Slot slot = ModFormats.targetSlot(e);
            List<String> did = applied(e, id);
            boolean done = false;
            for (String l : did)
                done |= DONE.matcher(l).find();
            JSONArray fields = new JSONArray();
            for (Map.Entry<String, String> f : e.fields.entrySet())
                fields.put(new JSONObject().put("name", f.getKey()).put("value", f.getValue())
                        .put("stock", e.kind.equals("weapon") ? stock.get(e.target + " " + f.getKey()) : null));
            String key = slotKey(e);
            JSONObject o = of(e).put("index", i).put("family", family(e)).put("slotClass", slot == null ? "" : slot.cls)
                    .put("matchText", ModFormats.matchText(e.match)).put("changes", changes(e.kind)).put("fields", fields).put("applied", new JSONArray(did))
                    .put("state", original.equals("missing") ? "missing" : did.isEmpty() ? "pending" : done ? "applied" : "skipped")
                    .put("slot", key == null ? "" : key).put("mod", id);
            es.put(o);
            entries.add(o);
            if (key == null)
                continue;
            if (!slots.containsKey(key))
                slots.put(key, new JSONObject().put("slot", key).put("family", family(e)).put("target", e.target).put("targetName", ModFormats.targetName(e))
                        .put("kind", e.kind).put("by", new JSONArray()));
            slots.get(key).getJSONArray("by").put(new JSONObject().put("mod", id).put("name", manifest.optString("name")).put("entry", i)
                    .put("active", on && !e.off && !original.equals("missing")).put("off", e.off).put("enabled", on));
        }
        enabled += on ? 1 : 0;
        JSONArray notes = manifest.optJSONArray("notes");
        mods.add(new JSONObject().put("id", id).put("name", manifest.optString("name")).put("source", manifest.optString("source"))
                .put("imported", manifest.optLong("imported")).put("enabled", on).put("notes", notes == null ? new JSONArray() : notes).put("entries", es)
                .put("stored", size(folder)).put("sources", sources == null ? new JSONArray() : sources).put("folder", folder.getPath())
                .put("storage", inPlace ? "in_place" : "copy").put("original", original).put("missing", original.equals("missing") ? broken : new JSONArray())
                .put("changed", original.equals("changed") ? broken : new JSONArray()).put("places", places));
    }

    /** Who wins where, and the lists to pick a slot from */
    void finish(JSONObject out) throws JSONException {
        JSONArray conflicts = new JSONArray();
        for (JSONObject s : slots.values()) {
            JSONArray by = s.getJSONArray("by");
            int active = 0, on = 0;
            String winner = "";
            for (int i = 0; i < by.length(); i++) {
                JSONObject b = by.getJSONObject(i);
                on += b.getBoolean("enabled") ? 1 : 0;
                if (b.getBoolean("active")) {
                    active++;
                    winner = b.getString("mod"); // the last one the game applies
                }
            }
            s.put("winner", winner).put("conflict", active > 1).put("resolved", active <= 1 && on > 1);
            if (active > 1)
                conflicts.put(s.getString("slot"));
        }
        for (JSONObject e : entries) {
            JSONObject s = slots.get(e.getString("slot"));
            JSONArray others = new JSONArray(), by = s == null ? new JSONArray() : s.getJSONArray("by");
            for (int i = 0; i < by.length(); i++)
                if (by.getJSONObject(i).getBoolean("enabled") && !by.getJSONObject(i).getString("mod").equals(e.getString("mod")))
                    others.put(by.getJSONObject(i).getString("name"));
            e.put("conflict", s != null && s.getBoolean("conflict")).put("others", others).put("wins", s != null && s.getString("winner").equals(e.getString("mod")));
        }
        List<JSONObject> overview = new ArrayList<>(slots.values());
        overview.sort((a, b) -> order(a).compareTo(order(b)));
        out.put("mods", new JSONArray(mods)).put("slots", new JSONArray(overview)).put("conflicts", conflicts).put("count", mods.size()).put("enabled", enabled)
                .put("vehicleSlots", slotList(ModFormats.slots().vehicles)).put("weaponSlots", slotList(ModFormats.slots().weapons));
    }

    private static String order(JSONObject s) {
        String family = s.optString("family");
        return (family.equals("vehicle") ? "0" : family.equals("weapon") ? "1" : "2") + s.optString("targetName") + s.optString("slot");
    }

    private static JSONArray slotList(List<ModFormats.Slot> table) throws JSONException {
        List<ModFormats.Slot> byName = new ArrayList<>(table);
        byName.sort((a, b) -> a.label.compareToIgnoreCase(b.label));
        JSONArray out = new JSONArray();
        for (ModFormats.Slot s : byName)
            out.put(new JSONObject().put("id", s.id).put("label", s.label).put("class", s.cls).put("model", s.model).put("modelId", s.modelId));
        return out;
    }

    // ---- files --------------------------------------------------------------------------------------------------------------

    private static long size(File f) {
        long n = f.isFile() ? f.length() : 0;
        File[] inside = f.listFiles();
        for (File x : inside == null ? new File[0] : inside)
            n += size(x);
        return n;
    }

    /** The chosen files (a chosen folder: every file in it), without the options */
    static List<File> files(String[] args, int from) {
        List<File> out = new ArrayList<>();
        for (int i = from; i < args.length; i++)
            if (!args[i].startsWith("--"))
                collect(new File(args[i]), out);
        return out;
    }

    private static void collect(File f, List<File> out) {
        File[] inside = f.listFiles();
        if (inside == null)
            out.add(f);
        else
            for (File x : inside)
                collect(x, out);
    }

    static void write(File to, String text) throws IOException {
        File part = new File(to.getPath() + ".part");
        Files.write(part.toPath(), text.getBytes(StandardCharsets.UTF_8));
        if (!part.renameTo(to))
            throw new IOException("can't write " + to.getName());
    }

    static void writeOrDrop(File f, StringBuilder text) throws IOException {
        if (text == null)
            f.delete();
        else
            write(f, text.toString());
    }

    /** A folder's name for a mod, not taken yet */
    static String newId(File dir, String title) {
        String base = title.toLowerCase(Locale.ROOT).replaceAll("[^a-z0-9]+", "_").replaceAll("^_+|_+$", "");
        base = base.isEmpty() ? "mod" : base.substring(0, Math.min(32, base.length()));
        String id = base;
        for (int i = 2; new File(dir, id).exists(); i++)
            id = base + "_" + i;
        return id;
    }

    static String safeName(String n) {
        String s = n.replaceAll("[^A-Za-z0-9_.\\-]+", "_");
        return s.isEmpty() || s.startsWith(".") ? "mod" + s : s;
    }

    static JSONObject info(String name, byte[] b) throws JSONException {
        return new JSONObject().put("name", name).put("size", b.length).put("sha256", sha256(b));
    }

    static String sha256(byte[] b) {
        try {
            StringBuilder s = new StringBuilder();
            for (byte x : MessageDigest.getInstance("SHA-256").digest(b))
                s.append(String.format(Locale.ROOT, "%02x", x));
            return s.toString();
        } catch (GeneralSecurityException e) {
            throw new IllegalStateException(e);
        }
    }

    static byte[] read(InputStream in) throws IOException {
        ByteArrayOutputStream out = new ByteArrayOutputStream();
        byte[] buf = new byte[1 << 16];
        for (int n; (n = in.read(buf)) > 0 && out.size() <= MAX_PICKED; )
            out.write(buf, 0, n);
        return out.toByteArray();
    }
}
