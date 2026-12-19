package dev.wie.ps4recomp;

import java.util.regex.Matcher;
import java.util.regex.Pattern;

/** Only accept complete presentation windows emitted by this renderer. */
final class FrameStats {
    private static final Pattern WINDOW = Pattern.compile("\\[PRESENT\\] flip=\\d+ scene=(\\d+) mult=\\d+ rate=-?\\d+ frames=120 fps=([0-9]+\\.[0-9]+) interval_p95_ms=([0-9]+\\.[0-9]+) ");
    private static final Pattern TIMING = Pattern.compile(" (acquire|compose|submit|present|gpu_wait|queue_lock|driver_ms)=([0-9]+\\.[0-9]+)");
    static String[] parse(String line) {
        Matcher m = WINDOW.matcher(line);
        if (!m.find()) return null;
        String fps = m.group(2) + " FPS";
        String brief = "场景 " + m.group(1) + " · " + fps + " · P95 " + m.group(3) + " ms";
        StringBuilder details = new StringBuilder(brief);
        Matcher parts = TIMING.matcher(line);
        while (parts.find()) details.append(" ").append(parts.group().trim());
        return new String[]{fps, details.toString()};
    }
}
