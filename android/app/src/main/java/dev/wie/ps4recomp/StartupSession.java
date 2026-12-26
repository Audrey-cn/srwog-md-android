package dev.wie.ps4recomp;

import android.app.ActivityManager;
import android.app.ApplicationExitInfo;
import android.content.Context;
import android.content.SharedPreferences;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.system.Os;
import android.util.Log;
import java.io.*;
import java.nio.file.Files;
import java.util.Date;

final class StartupSession {
    static boolean running;
    private final Context app;
    final SharedPreferences prefs;
    private final File watchdog;
    private final Handler main = new Handler(Looper.getMainLooper());

    StartupSession(Context context) {
        app = context.getApplicationContext();
        prefs = app.getSharedPreferences("graphics_boot", Context.MODE_PRIVATE);
        watchdog = new File(app.getFilesDir(), "vk_driver_state.txt");
    }

    String value(String key) { return prefs.getString(key, ""); }
    int failures() { return prefs.getInt("failures", 0); }

    private static String readWatchdog(File watchdog) {
        try (BufferedReader in = new BufferedReader(new FileReader(watchdog))) {
            String line = in.readLine();
            if (line != null && line.matches("track=(system|turnip) pending=[01]")) return line;
        } catch (IOException ignored) {}
        return "";
    }

    private boolean sample() {
        return sample(prefs, watchdog);
    }

    static boolean sample(SharedPreferences prefs, File watchdog) {
        if (!prefs.getBoolean("pending", false)) return false;
        String line = readWatchdog(watchdog);
        if (line.isEmpty()) return false;
        String driver = line.split(" ")[0].substring(6);
        if (line.endsWith("=0")) {
            stable(prefs, driver, "native");
            return true;
        }
        if (!driver.equals(prefs.getString("actual",""))) {
            prefs.edit().putString("actual", driver).putString("stage", "渲染器初始化").commit();
        }
        return false;
    }

    private static void stable(SharedPreferences prefs, String driver, String source) {
        NativeUpdates.confirm(prefs.edit()).putBoolean("pending", false).putString("stable", driver)
                .putBoolean("safe", prefs.getBoolean("tryingSafe", false))
                .putInt("failures", 0).remove("failed").putString("stage", "已通过启动检查")
                .putString("actual", driver).putString("evidence", source).commit();
    }

    // Only inspect our own renderer tag and PID. No raw logs go into the report.
    private boolean presentationEvidence() {
        Process reader = null;
        try {
            reader = new ProcessBuilder("/system/bin/logcat", "-b", "main", "-d", "-v", "epoch",
                    "--pid=" + android.os.Process.myPid(), "-s", "M1C_TRACE:I").start();
            try (BufferedReader lines = new BufferedReader(new InputStreamReader(reader.getInputStream()))) {
                String line;
                long start = prefs.getLong("time", Long.MAX_VALUE);
                while ((line = lines.readLine()) != null)
                    if (StartupPolicy.presented(line, start)) return true;
            }
        } catch (IOException | SecurityException ignored) {
            // The native watchdog remains authoritative on devices that restrict log access.
        } finally {
            if (reader != null) reader.destroy();
        }
        return false;
    }

    private int samples;
    private void monitor() {
        if (!prefs.getBoolean("pending", false) || sample()) return;
        File base = GameLocation.current(app);
        if (base != null && new File(base, "shader-cache.log").lastModified() >= prefs.getLong("time", 0)) {
            stage("渲染器就绪，等待稳定显示");
            if (++samples % 10 == 0 && samples <= 60 && !value("actual").isEmpty()) {
                new Thread(() -> {
                    if (presentationEvidence()) main.post(() -> {
                        if (prefs.getBoolean("pending", false)) stable(prefs, value("actual"), "present");
                    });
                }, "PresentationCheck").start();
            }
        }
        main.postDelayed(this::monitor, samples >= 60 ? 5000 : 800);
    }

    void stage(String name) {
        if (!value("stage").equals(name)) prefs.edit().putString("stage", name).commit();
    }

    void foreground(boolean active) {
        if (prefs.getBoolean("pending", false))
            prefs.edit().putBoolean("foreground", active).apply();
    }

    // Read the previous attempt once. A task swipe, update or OS reclaim is not a GPU failure.
    void reconcile() {
        if (running || !prefs.getBoolean("pending", false) || sample()) return;
        int reason = -1, status = 0;
        long crashAt = 0, selfExitAt = 0;
        if (Build.VERSION.SDK_INT >= 30) {
            try {
                ActivityManager manager = app.getSystemService(ActivityManager.class);
                for (ApplicationExitInfo exit : manager.getHistoricalProcessExitReasons(
                        null, prefs.getInt("pid", 0), 5)) {
                    if (!app.getPackageName().equals(exit.getProcessName()) ||
                            exit.getTimestamp() < prefs.getLong("time", 0)) continue;
                    reason = exit.getReason();
                    status = exit.getStatus();
                    if (reason == 5) crashAt = exit.getTimestamp();
                    if (reason == ApplicationExitInfo.REASON_EXIT_SELF && status == 1)
                        selfExitAt = exit.getTimestamp();
                    break;
                }
            } catch (RuntimeException ignored) {}
        }
        boolean failed = StartupPolicy.crashed(reason, prefs.getBoolean("foreground", true))
                || (reason == 1 && status != 0) || (reason == 2 && (status == 11 || status == 6));
        String last = value("actual").isEmpty() ? value("requested") : value("actual");
        String summary = new Date(prefs.getLong("time", 0)) + " · " + last + " · "
                + value("stage") + " · exit=" + reason + " status=" + status;
        SharedPreferences.Editor edit = prefs.edit().putBoolean("pending", false)
                .putString("exit", summary).putLong("selfExitAt", selfExitAt);
        if (failed) UpdateStore.rollback(prefs, edit);
        if (failed) edit.putLong("crashAt", crashAt).putInt("failures", failures()+1).putString("failed", value("actual"))
                .putString("failure", summary);
        edit.commit();
    }

    // Called before the renderer starts submitting frames. Preserve the actual
    // driver and result even when the watchdog has not yet taken its first sample.
    void vulkan(String detail, boolean fatal) {
        sample();
        String trace = value("vkStartup");
        Log.i("GraphicsBoot", detail);
        SharedPreferences.Editor edit = prefs.edit().putString("vkStartup", StartupPolicy.appendTrace(trace, detail));
        if (fatal) {
            String last = value("actual").isEmpty() ? value("requested") : value("actual");
            String summary = new Date() + " · " + last + " · " + detail;
            UpdateStore.rollback(prefs, edit);
            edit.putBoolean("pending", false).putString("stage", "Vulkan 启动保护")
                    .putInt("failures", failures()+1).putString("failed", last)
                    .putString("failure", summary).putString("exit", summary).remove("crashAt");
        }
        edit.commit();
    }

    void identify(String record) {
        String key = Build.FINGERPRINT + "/" + record;
        if (!value("identity").equals(key)) {
            prefs.edit().putString("identity", key).putString("probe", record).remove("stable").remove("failed")
                    .remove("failures").remove("safe").commit();
        }
    }

    StartupPolicy.Plan auto(StartupPolicy gpu) {
        String failed = "加载运行库".equals(value("stage")) ? "" : value("failed");
        StartupPolicy.Plan plan = gpu.choose(failures(), failed, value("stable"), prefs.getBoolean("safe", false));
        return new UpdateStore(app).automatic(gpu, plan);
    }

    private static void env(String key, String val) throws android.system.ErrnoException {
        Os.setenv(key, val, true);
    }

    void prepare(StartupPolicy.Plan plan) throws Exception {
        if (running) throw new IllegalStateException();
        File storage = app.getExternalFilesDir(null);
        // A cached GPU plan does not establish the save namespace after process death.
        if (storage == null || !GameArchive.ready(GameLocation.current(app)))
            throw new IOException("Game data or title metadata unavailable");
        SaveArchive.recover(storage);
        env("PS4_SAVEDATA_DIR", new File(storage,"saves").getAbsolutePath());
        if (watchdog.exists() && !watchdog.delete()) throw new IOException();
        env("PS4_USE_TURNIP", StartupPolicy.TURNIP.equals(plan.driver) ? "1" : "0");
        // Never pass a Turnip cache to an alternate system driver (or vice versa).
        if (plan.safe || StartupPolicy.SYSTEM.equals(plan.driver)) {
            File clean = new File(app.getFilesDir(), plan.safe ? "compat_gpu" : "system_gpu");
            if (!clean.isDirectory() && !clean.mkdir()) throw new IOException();
            env("PS4RT_GPU_USER_DIR", clean.getAbsolutePath() + "/");
        }
        // Only snapshots advertising the presentation-only contract may consume this.
        if (new NativeUpdates(app).supportsFrameLimit()) {
            int fps = prefs.getInt("presentLimit", 0);
            if (fps == 30 || fps == 45 || fps == 60) env("PS4RT_PRESENT_LIMIT", Integer.toString(fps));
        }
        if (!plan.safe) {
            if (!value("warmupOption").isEmpty()) env("PS4RT_SHADER_WARMUP", value("warmupOption"));
            if (!value("asyncOption").isEmpty()) env("PS4RT_ASYNC_PRESENT", value("asyncOption"));
        }
        if (plan.safe) {
            env("PS4RT_COMPAT", "1");
            for (String key : new String[]{"SHADER_WARMUP","BACKGROUND_WARMUP","WARMUP_ONCE",
                    "PIPELINE_CACHE","PIPELINE_BINARIES","PARALLEL_WARMUP","ASYNC_PRESENT",
                    "ASYNC_SHADERS","ASYNC_FENCES","DRAW_PIPE","RCAS","FSR1"})
                env("PS4RT_" + key, "0");
            env("PS4RT_FULL_BARRIERS", "1");
            env("PS4RT_VSYNC", "1");
        }
        if (!prefs.edit().remove("frameWindow").putBoolean("pending", true).putBoolean("foreground", true)
                .putString("requested", plan.driver).remove("selfExitAt").remove("crashAt").remove("vkStartup").remove("actual").remove("evidence").putBoolean("tryingSafe", plan.safe)
                .putInt("pid", android.os.Process.myPid()).putLong("time", System.currentTimeMillis())
                .putString("stage", "加载运行库").commit()) throw new IOException();
        running = true;
        Log.i("GraphicsBoot", "Selected " + plan.driver + " compatibility=" + plan.safe);
        main.postDelayed(this::monitor, 400);
    }

    // Only fixed renderer-owned paths. Never recurse through a link or external game data.
    static void clearCaches(File root) throws IOException {
        for (String profile : new String[]{"", "compat_gpu/", "system_gpu/"}) {
            for (String dir : new String[]{"shader_cache", "cache/CUSA04712", "cache/CUSA00000"}) {
                File cache = new File(root, profile + dir);
                if (!cache.getAbsoluteFile().equals(cache.getCanonicalFile())) throw new IOException();
                remove(cache);
            }
        }
    }

    private static void remove(File file) throws IOException {
        if (Files.isSymbolicLink(file.toPath())) throw new IOException();
        if (!file.exists()) return;
        if (file.isDirectory()) {
            File[] children = file.listFiles();
            if (children == null) throw new IOException();
            for (File child : children) remove(child);
        }
        if (!file.delete()) throw new IOException();
    }

    // Run only on the feedback/export worker. A missing or rotated log
    // supplies no evidence about the cause of an exit.
    String crashFrames() {
        long end = prefs.getLong("selfExitAt", 0);
        if (end > 0) {
            int pid = prefs.getInt("pid", 0);
            if (pid <= 0) return "";
            Process reader = null;
            try {
                reader = new ProcessBuilder("/system/bin/logcat", "-b", "main", "-d", "-v", "epoch",
                        "--pid=" + pid, "-s", "PS4CRASH:E").start();
                try (BufferedReader lines = new BufferedReader(new InputStreamReader(reader.getInputStream()))) {
                    return CrashFrames.handled(lines, pid, prefs.getLong("time", 0), end);
                }
            } catch (IOException | SecurityException ignored) { return ""; }
            finally { if (reader != null) reader.destroy(); }
        }
        long time = prefs.getLong("crashAt", 0);
        if (Build.VERSION.SDK_INT < 31) return "";
        try {
            for (ApplicationExitInfo exit : app.getSystemService(ActivityManager.class)
                    .getHistoricalProcessExitReasons(null, 0, 16)) {
                if (exit.getReason() != ApplicationExitInfo.REASON_CRASH_NATIVE ||
                        !app.getPackageName().equals(exit.getProcessName())) continue;
                if (exit.getTimestamp() != time && exit.getTimestamp() < prefs.getLong("time", Long.MAX_VALUE))
                    continue;
                String frames = CrashFrames.extract(exit.getTraceInputStream());
                if (!frames.isEmpty()) return "\n原生异常  " + new Date(exit.getTimestamp()) +
                        " · signal=" + exit.getStatus() + frames;
            }
        } catch (IOException | RuntimeException ignored) {}
        return "";
    }

    String report(String gpu, String issue) {
        String version = "?";
        try { version = app.getPackageManager().getPackageInfo(app.getPackageName(), 0).versionName; }
        catch (Exception ignored) {}
        ReleaseFeed live = new UpdateStore(app).active();
        return "月之民 · 图形诊断  " + version + " · 配置 " + (live == null ? "内置" : live.revision) + "\n" + Build.MANUFACTURER + " " + Build.MODEL
                + " · Android " + Build.VERSION.RELEASE + " / API " + Build.VERSION.SDK_INT
                + " · page=" + Os.sysconf(android.system.OsConstants._SC_PAGESIZE)
                + "\n" + new NativeUpdates(app).status() + "\n" + CpuRuntime.details(app) + "\n" + gpu + "\n" + issue + "\n最近阶段  " + value("stage")
                + "\n请求驱动  " + value("requested") + " · 实际驱动  " + value("actual")
                + (value("vkStartup").isEmpty() ? "" : "\n运行库检测\n" + value("vkStartup"))
                + "\n兼容模式  " + prefs.getBoolean("tryingSafe", false)
                + (value("frameWindow").isEmpty() ? "" : "\n最近渲染采样  " + value("frameWindow"))
                + "\n已验证驱动  " + value("stable") + " " + value("evidence") + "\n连续失败  " + failures()
                + "\n最近退出  " + value("exit") + "\n启动异常  " + value("failure") + "\n";
    }
}
