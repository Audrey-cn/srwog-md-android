package dev.wie.ps4recomp;

import java.io.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.util.*;

/** Keep unowned options in the renderer's existing configuration file. */
final class GraphicsProfile {
    static final String[] KEYS = {"scale","anisotropy","cas","shader_warmup","async_present"};
    static final String[][] OPTIONS = {
        {"","720","900","1080"}, {"","0","2","4","8","16"}, {"","0","0.25","0.5"},
        {"","1","0"}, {"","1","0"}
    };
    private final File file;
    private final List<String> rest = new ArrayList<>();
    final int[] selected = new int[KEYS.length];

    GraphicsProfile(File base) throws IOException {
        if (base == null) throw new IOException();
        file = new File(base, "render_scale.txt");
        if (!file.exists()) return;
        if (Files.isSymbolicLink(file.toPath()) || file.length() > 65536) throw new IOException();
        for (String line : Files.readAllLines(file.toPath(), StandardCharsets.UTF_8)) {
            String entry = line.trim();
            if (entry.matches("[0-9]+")) entry = "scale=" + entry;
            int k = entry.indexOf('=');
            int i = k < 0 ? -1 : Arrays.asList(KEYS).indexOf(entry.substring(0, k));
            if (i < 0) { rest.add(line); continue; }
            String value = entry.substring(k+1);
            int choice = Arrays.asList(OPTIONS[i]).indexOf(value);
            if (choice < 0) rest.add(line);
            else selected[i] = choice;
        }
    }

    void save() throws IOException {
        File tmp = File.createTempFile("graphics-", ".tmp", file.getParentFile());
        try {
            List<String> lines = new ArrayList<>(rest);
            // Warmup and presentation are set via the launch environment so safe mode can override them.
            for (int i=0; i<3; ++i)
                if (selected[i] > 0) lines.add(KEYS[i] + "=" + OPTIONS[i][selected[i]]);
            Files.write(tmp.toPath(), lines, StandardCharsets.UTF_8);
            Files.move(tmp.toPath(), file.toPath(), StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING);
        } finally { tmp.delete(); }
    }
}
