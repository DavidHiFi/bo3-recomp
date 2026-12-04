package com.bo3recomp;

import android.content.Context;

import java.io.File;
import java.io.FileOutputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.HashMap;
import java.util.Map;

// Local play statistics for the launcher (stats.txt in the data folder: KEY=VALUE lines): time played and
// starts per mode. Each game process only writes its own mode's keys (zm_* / mp_*); the launcher reads.
public class Stats {
    static long resumedAt;

    static File file(Context c) { return new File(Installer.dataDir(c), "stats.txt"); }

    public static Map<String, Long> read(Context c) {
        Map<String, Long> m = new HashMap<>();
        try {
            for (String l : Files.readAllLines(file(c).toPath(), StandardCharsets.UTF_8)) {
                int eq = l.indexOf('=');
                if (eq > 0) m.put(l.substring(0, eq), Long.parseLong(l.substring(eq + 1).trim()));
            }
        } catch (Exception ignored) { }
        return m;
    }

    static void add(Context c, String mode, long ms, int runs) {
        Map<String, Long> m = read(c);
        String t = mode + "_ms", r = mode + "_runs";
        m.put(t, (m.containsKey(t) ? m.get(t) : 0L) + ms);
        m.put(r, (m.containsKey(r) ? m.get(r) : 0L) + runs);
        StringBuilder sb = new StringBuilder();
        for (Map.Entry<String, Long> e : m.entrySet()) sb.append(e.getKey()).append('=').append(e.getValue()).append('\n');
        try (FileOutputStream o = new FileOutputStream(file(c))) {
            o.write(sb.toString().getBytes(StandardCharsets.UTF_8));
        } catch (Exception ignored) { }
    }

    // game activity lifecycle: counts the time the game is in front (and one start per process start)
    public static void started(Context c, String mode) { add(c, mode, 0, 1); }
    public static void resumed() { resumedAt = System.currentTimeMillis(); }
    public static void paused(Context c, String mode) {
        if (resumedAt == 0) return;
        long ms = System.currentTimeMillis() - resumedAt;
        resumedAt = 0;
        if (ms > 0 && ms < 24L * 3600 * 1000) add(c, mode, ms, 0);
    }
}
