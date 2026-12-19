package dev.wie.ps4recomp;

import java.util.Locale;

/** Pure selection logic. The system probe cannot certify a different ICD. */
final class StartupPolicy {
    static final String SYSTEM = "system", TURNIP = "turnip";
    private static final int VK13 = (1 << 22) | (3 << 12);
    final String name, details, missing;
    final boolean turnip, system;
    final String preferred;

    private static String version(int v) {
        return (v >>> 22) + "." + ((v >>> 12) & 1023) + "." + (v & 4095);
    }

    StartupPolicy(String record, boolean bundled) {
        String[] f = record.split("\\|", -1);
        if (f.length != 11 || f[0].isEmpty()) throw new IllegalArgumentException(record);
        name = f[0];
        int loader = Integer.parseInt(f[4]), api = Integer.parseInt(f[5]);
        String lower = name.toLowerCase(Locale.ROOT);
        turnip = bundled && ("5143".equalsIgnoreCase(f[1]) || "0".equals(f[1]))
                && lower.contains("adreno");
        StringBuilder required = new StringBuilder();
        if (loader < VK13 || api < VK13) required.append("Vulkan 1.3 ");
        if (!"1".equals(f[6])) required.append("BCn ");
        if (!"1".equals(f[7])) required.append("动态渲染 ");
        if (!"1".equals(f[8])) required.append("同步 2 ");
        if (!"1".equals(f[9])) required.append("交换链 ");
        if (Integer.parseInt(f[10]) <= 0) required.append("显示格式 ");
        missing = required.toString().trim();
        system = missing.isEmpty();
        preferred = turnip ? TURNIP : system ? SYSTEM : "";
        details = name + "  ·  Vulkan " + version(api) + "\n系统驱动 " + f[3]
                + "  ·  加载器 " + version(loader) + "  ·  GPU " + f[1] + ":" + f[2]
                + "\nBCn " + flag(f[6]) + "  ·  动态渲染 " + flag(f[7]) + "  ·  同步 2 " + flag(f[8])
                + "  ·  交换链 " + flag(f[9]) + "  ·  显示格式 " + f[10];
    }

    private static String flag(String bit) { return "1".equals(bit) ? "✓" : "×"; }

    boolean canRetryPolicy(boolean oldSafe, boolean oldSystem, boolean safe, boolean useSystem) {
        if (preferred.isEmpty()) return false;
        return (safe && !oldSafe) || (system && useSystem && !oldSystem);
    }

    boolean supports(String track) {
        return TURNIP.equals(track) ? turnip : SYSTEM.equals(track) && system;
    }

    static final class Plan {
        final String driver;
        final boolean safe;
        Plan(String driver, boolean safe) { this.driver = driver; this.safe = safe; }
    }

    Plan choose(int failures, String failed, String known, boolean safe) {
        if (preferred.isEmpty() || failures >= 2) return null;
        if (failures == 1) {
            String alternate = failed.isEmpty() ? preferred : TURNIP.equals(failed) ? SYSTEM : TURNIP;
            return new Plan(supports(alternate) ? alternate : preferred, true);
        }
        return supports(known) ? new Plan(known, safe) : new Plan(preferred, false);
    }

    // Legacy Android builds may leave the native watchdog pending even after presentation.
    // Accept only this launch's renderer samples, never a stale frame history file.
    static boolean presented(String line, long start) {
        int at = line.indexOf("M1C_TRACE: [PRESENT] flip=");
        if (at < 0 || !line.contains(" frames=120 ") || !line.contains(" composite=120 ")) return false;
        try {
            String trimmed = line.trim();
            long stamp = (long)(1000 * Double.parseDouble(trimmed.substring(0, trimmed.indexOf(' '))));
            int begin = at + "M1C_TRACE: [PRESENT] flip=".length();
            return stamp >= start && Long.parseLong(line.substring(begin, line.indexOf(' ', begin))) >= 300;
        } catch (IllegalArgumentException | IndexOutOfBoundsException bad) {
            return false;
        }
    }

    // Keep the GPU identity and the newest completed startup steps.
    static String appendTrace(String trace, String detail) {
        if (trace.equals(detail) || trace.endsWith("\n" + detail)) return trace;
        String joined = trace.isEmpty() ? detail : trace + "\n" + detail;
        while (joined.length() > 640) {
            int keep = 0;
            while (joined.startsWith("queues=", keep) || joined.startsWith("GPU=", keep)) {
                int end = joined.indexOf('\n', keep);
                if (end < 0) break;
                keep = end + 1;
            }
            int next = joined.indexOf('\n', keep);
            if (next < 0) {
                next = joined.indexOf('\n');
                if (next < 0) return joined.substring(joined.length() - 640);
                keep = 0;
            }
            joined = joined.substring(0, keep) + joined.substring(next + 1);
        }
        return joined;
    }

    static boolean crashed(int reason, boolean foreground) {
        // ApplicationExitInfo: Java crash, native crash, ANR. Pre-30 lacks exit info.
        return reason == 4 || reason == 5 || reason == 6 || (reason == -1 && foreground);
    }
}
