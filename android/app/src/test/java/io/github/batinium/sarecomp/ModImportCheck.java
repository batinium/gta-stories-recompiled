// [android] A plain-JVM check of the Java half of picking a mod (ModImport), no Android or JUnit:
//
//   python3 tools/android.py mods-check
//
// The capped copy stops and deletes a file over the cap; a picked name loses its folders.
package io.github.batinium.sarecomp;

import java.io.ByteArrayInputStream;
import java.io.File;
import java.nio.file.Files;

public final class ModImportCheck {
    private static int failures, checks;

    private static void check(boolean ok, String what) {
        checks++;
        if (!ok) {
            failures++;
            System.out.println("FAIL " + what);
        }
    }

    public static void main(String[] args) throws Exception {
        File dir = Files.createTempDirectory("modimport").toFile();
        File out = new File(dir, "a.bin");
        byte[] data = new byte[300000];
        data[12345] = 7;
        check(ModImport.copyFile(new ByteArrayInputStream(data), out, new ModImport.Copy(1 << 20)) == null, "copy with room");
        check(out.length() == data.length && Files.readAllBytes(out.toPath())[12345] == 7, "copied byte for byte");
        ModImport.Copy small = new ModImport.Copy(1000);
        String err = ModImport.copyFile(new ByteArrayInputStream(data), out, small);
        check(err != null && err.contains("free space") && small.full(), "more than the room: " + err);
        check(!out.exists(), "the partial copy is deleted");
        ModImport.Copy stopped = new ModImport.Copy(1 << 20);
        stopped.cancel();
        check("cancelled".equals(ModImport.copyFile(new ByteArrayInputStream(data), out, stopped)) && !out.exists() && !stopped.full(), "Cancel stops it and deletes the copy");
        check(ModImport.Copy.to(dir).room() <= Math.max(0, dir.getUsableSpace()), "the room is what is free");
        check(ModImport.sizeText(12960L << 20).equals("12.7 GB") && ModImport.sizeText(340L << 20).equals("340 MB"), "sizes");
        check(ModImport.copyFile(new ByteArrayInputStream(new byte[0]), out, new ModImport.Copy(10)) == null && out.length() == 0, "an empty file");

        check(ModImport.displayName("cars/Cool Car.zip", 1).equals("Cool Car.zip"), "folders dropped");
        check(ModImport.displayName("..", 2).equals("mod-2") && ModImport.displayName(null, 3).equals("mod-3"), "unusable names");
        check(ModImport.displayName("a\\b\\c.cs", 1).equals("c.cs"), "backslashes");

        //noinspection ResultOfMethodCallIgnored
        out.delete();
        //noinspection ResultOfMethodCallIgnored
        dir.delete();
        System.out.println("ModImportCheck: " + (checks - failures) + " passed, " + failures + " failed");
        System.exit(failures == 0 ? 0 : 1);
    }
}
