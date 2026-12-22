// [android] A plain-JVM check of ProcessTree, no Android or JUnit:
//
//   python3 tools/android.py device-check
//
// A made-up /proc: the build's process, its compilers and theirs are found; the launcher beside it, its parent and itself are not.
package io.github.batinium.sarecomp;

import java.io.File;
import java.io.IOException;
import java.nio.file.Files;
import java.util.Arrays;
import java.util.HashSet;
import java.util.List;

public final class ProcessTreeCheck {
    private static int failures;

    private static void check(boolean ok, String what) {
        if (!ok) {
            failures++;
            System.out.println("FAIL " + what);
        }
    }

    private static void process(File proc, String pid, String name, int parent) throws IOException {
        File dir = new File(proc, pid);
        Files.createDirectory(dir.toPath());
        Files.write(new File(dir, "stat").toPath(), (pid + " (" + name + ") S " + parent + " 700 0 0 -1").getBytes());
    }

    public static void main(String[] args) throws Exception {
        File proc = Files.createTempDirectory("proc").toFile();
        process(proc, "700", "zygote64", 1);
        process(proc, "800", "sarecomp", 700); // the launcher on screen, same group
        process(proc, "900", "recomp:build", 700);
        process(proc, "901", "linker64", 900); // python
        process(proc, "902", "a) S 800 (b", 901); // a name made to mislead
        process(proc, "903", "linker64", 902);
        process(proc, "850", "probe", 800);
        Files.createDirectory(new File(proc, "904").toPath()); // just ended: no stat
        Files.createDirectory(new File(proc, "self").toPath());
        List<Integer> found = ProcessTree.under(proc, 900);
        check(new HashSet<>(found).equals(new HashSet<>(Arrays.asList(901, 902, 903))) && found.size() == 3, "the tree: " + found);
        check(found.indexOf(901) < found.indexOf(902) && found.indexOf(902) < found.indexOf(903), "parents first: " + found);
        check(ProcessTree.under(proc, 903).isEmpty(), "no children");
        check(ProcessTree.under(new File(proc, "none"), 900).isEmpty(), "no /proc");
        if (failures > 0)
            System.exit(1);
        System.out.println("ProcessTreeCheck: ok");
    }
}
