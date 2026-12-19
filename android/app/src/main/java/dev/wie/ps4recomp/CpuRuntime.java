package dev.wie.ps4recomp;

import android.content.Context;
import java.io.File;

final class CpuRuntime {
    private static native int capabilities();
    private static final int FLAGS = read();
    private static int read() {
        try { System.loadLibrary("cpu_caps"); return capabilities(); }
        catch (LinkageError unavailable) { return -1; }
    }

    static boolean compatible(Context context) {
        // The emulator's gfxstream bridge needs the guarded Vulkan queries
        // even when the virtual CPU exposes every fast-path instruction.
        return (FLAGS != 31 || "ranchu".equals(android.os.Build.HARDWARE)) && new File(context.getApplicationInfo().nativeLibraryDir,
                "libmain_compat.so").isFile();
    }

    static String blocked(Context context) {
        if (FLAGS < 0) return "";
        if ((FLAGS & 1) == 0) return "处理器缺少 LSE 原子指令，当前运行库无法启动";
        return FLAGS != 31 && !compatible(context) ? "处理器需要兼容运行库，请检查更新" : "";
    }

    static String details(Context context) {
        if (FLAGS < 0) return "CPU 扩展检测不可用";
        StringBuilder out = new StringBuilder(compatible(context) ? "CPU 兼容库" : "CPU 标准库");
        String[] names = {"LSE", "RCpc", "RCpc2", "FlagM", "FlagM2"};
        for (int i = 0; i < names.length; i++) out.append(" ").append(names[i])
                .append((FLAGS & (1 << i)) == 0 ? "×" : "✓");
        return out.toString();
    }
}
