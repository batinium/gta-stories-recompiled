// [android] Which processes this one started, and theirs: what BuildService stops with itself. The process group is no measure
// for it: Android puts the app's processes in one group (seen on Android 17), so kill(0) also ended the launcher on screen.
// No Android classes: checked on a computer's JVM (ProcessTreeCheck, python3 tools/android.py device-check).
package io.github.batinium.sarecomp;

import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

final class ProcessTree {
    private ProcessTree() {}

    /** The processes under `root` (not itself), parents before their children. `proc` is /proc. */
    static List<Integer> under(File proc, int root) {
        Map<Integer, List<Integer>> children = new HashMap<>();
        String[] names = proc.list();
        for (String name : names != null ? names : new String[0]) {
            if (name.isEmpty() || !Character.isDigit(name.charAt(0)))
                continue;
            try {
                int pid = Integer.parseInt(name), parent = parentOf(new File(proc, name + "/stat"));
                if (parent > 0)
                    children.computeIfAbsent(parent, k -> new ArrayList<>()).add(pid);
            } catch (IOException | NumberFormatException ignored) {
                // it ended meanwhile, or is another app's
            }
        }
        List<Integer> found = new ArrayList<>();
        List<Integer> next = children.getOrDefault(root, new ArrayList<>());
        for (int i = 0; i < next.size(); ++i) {
            int pid = next.get(i);
            if (pid == root || found.contains(pid))
                continue;
            found.add(pid);
            next.addAll(children.getOrDefault(pid, new ArrayList<>()));
        }
        return found;
    }

    /** The parent in a /proc/PID/stat line: "pid (name) state parent ...", where the name may hold spaces and brackets */
    static int parentOf(File stat) throws IOException {
        byte[] buf = new byte[512];
        int n;
        try (InputStream in = new FileInputStream(stat)) {
            n = in.read(buf);
        }
        String line = n > 0 ? new String(buf, 0, n, StandardCharsets.ISO_8859_1) : "";
        String[] after = line.substring(line.lastIndexOf(')') + 1).trim().split(" ");
        return after.length > 1 ? Integer.parseInt(after[1]) : 0;
    }
}
