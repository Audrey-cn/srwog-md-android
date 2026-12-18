package dev.wie.ps4recomp;

import android.app.Activity;
import android.content.*;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.os.*;
import android.view.*;
import android.widget.*;
import java.io.*;
import java.nio.charset.StandardCharsets;
import java.util.concurrent.Executors;
import java.util.concurrent.ExecutorService;

/** Launcher and independent recovery UI. No SDL or renderer initialization until launch(). */
public final class StartupActivity extends Activity {
    private final Handler ui = new Handler(Looper.getMainLooper());
    private final ExecutorService worker = Executors.newSingleThreadExecutor();
    private StartupSession session;
    private StartupPolicy gpu;
    private boolean bound, busy, manual, foreground;
    private String issue = "";
    private LinearLayout column;
    private TextView status;
    private StartupPolicy.Plan deferred;
    private static final String DIAGNOSTICS = "dev.wie.ps4recomp.DIAGNOSTICS";
    private final Messenger response = new Messenger(new Handler(Looper.getMainLooper(), message -> {
        checked(message.getData().getString("gpu", ""));
        return true;
    }));
    private final ServiceConnection connection = new ServiceConnection() {
        public void onServiceConnected(ComponentName name, IBinder binder) {
            Message request = Message.obtain();
            request.replyTo = response;
            try { new Messenger(binder).send(request); }
            catch (RemoteException e) { checked("驱动检测进程异常退出"); }
        }
        public void onServiceDisconnected(ComponentName name) { checked("驱动检测进程异常退出"); }
        public void onBindingDied(ComponentName name) { checked("无法连接驱动检测进程"); }
    };
    private final Runnable timeout = () -> checked("驱动检测超时");

    @Override public void onCreate(Bundle saved) {
        super.onCreate(saved);
        session = new StartupSession(this);
        manual = DIAGNOSTICS.equals(getIntent().getAction());
        if (StartupSession.running && !manual) { enterGame(); return; }
        session.reconcile();
        try {
            android.content.pm.ShortcutManager shortcuts = getSystemService(android.content.pm.ShortcutManager.class);
            if (shortcuts != null && shortcuts.getDynamicShortcuts().isEmpty()) {
                shortcuts.addDynamicShortcuts(java.util.Collections.singletonList(
                    new android.content.pm.ShortcutInfo.Builder(this, "graphics")
                        .setShortLabel("图形与启动")
                        .setIcon(android.graphics.drawable.Icon.createWithResource(this, android.R.drawable.ic_menu_manage))
                        .setIntent(new Intent(this, StartupActivity.class).setAction(DIAGNOSTICS))
                        .build()));
            }
        } catch (RuntimeException ignored) { /* Some launchers lack shortcuts. */ }
        ScrollView scroll = new ScrollView(this);
        scroll.setBackgroundColor(0xff091625);
        scroll.setFillViewport(true);
        column = new LinearLayout(this);
        column.setOrientation(LinearLayout.VERTICAL);
        column.setGravity(Gravity.CENTER);
        column.setPadding(dp(20), dp(18), dp(20), dp(18));
        scroll.addView(column);
        setContentView(scroll);
        probe();
    }

    @Override protected void onResume() {
        super.onResume();
        foreground = true;
        if (deferred != null) { StartupPolicy.Plan p = deferred; deferred = null; launch(p); }
    }

    @Override protected void onPause() { foreground = false; super.onPause(); }

    private void probe() {
        if (busy || bound) return;
        gpu = null;
        column.removeAllViews();
        label("正在检查图形设备…", 18, 0xffd8eeff);
        bound = bindService(new Intent(this, GpuProbe.class), connection, BIND_AUTO_CREATE);
        if (!bound) { show("无法启动驱动检测"); return; }
        ui.postDelayed(timeout, 8000);
    }

    private void stopProbe() {
        ui.removeCallbacks(timeout);
        if (bound) { bound = false; unbindService(connection); }
    }

    private void checked(String record) {
        if (!bound || isFinishing()) return;
        stopProbe();
        try {
            File library = new File(getApplicationInfo().nativeLibraryDir, "libvulkan_freedreno.so");
            gpu = new StartupPolicy(record, library.isFile());
        } catch (IllegalArgumentException e) {
            show("未完成 Vulkan 检测  " + record);
            return;
        }
        session.identify(record);
        if (gpu.preferred.isEmpty()) { show("系统驱动缺少  " + gpu.missing); return; }
        if (StartupSession.running) { show("游戏运行中，退出游戏后可更改驱动"); return; }
        StartupPolicy.Plan plan = session.auto(gpu);
        if (plan == null) { show("连续启动失败，请选择恢复方式"); return; }
        if (manual) { show("选择图形配置并启动游戏"); return; }
        launch(plan);
    }

    private void launch(StartupPolicy.Plan plan) {
        if (busy || StartupSession.running || gpu == null || !gpu.supports(plan.driver)) return;
        if (!foreground) { deferred = plan; return; }
        busy = true;
        try {
            session.prepare(plan);
            enterGame();
        } catch (Exception e) {
            busy = false;
            show("无法准备启动环境  " + e.getClass().getSimpleName());
        }
    }

    private void enterGame() {
        startActivity(new Intent(this, MainActivity.class).addFlags(Intent.FLAG_ACTIVITY_REORDER_TO_FRONT));
        finish();
    }

    private void show(String message) {
        issue = message;
        column.removeAllViews();
        label("图形与启动", 23, 0xfff0f7ff).setTypeface(Typeface.DEFAULT_BOLD);
        label(message, 15, 0xffffcf81);
        if (gpu != null) label(gpu.details, 13, 0xffaccade);
        if (session.failures() > 0)
            label("连续失败 " + session.failures() + " 次  ·  " + session.value("stage"), 14, 0xfff5ad95);
        if (!StartupSession.running) {
            if (gpu != null && !gpu.preferred.isEmpty()) {
                String last = session.value("failed");
                StartupPolicy.Plan repair = gpu.choose(last.isEmpty() ? 0 : 1, last, "", false);
                LinearLayout primary = row();
                button(primary, "自动修复并启动", true, v -> launch(repair));
                button(primary, "兼容模式启动", false, v ->
                        launch(new StartupPolicy.Plan(gpu.preferred, true)));
                LinearLayout drivers = row();
                if (gpu.turnip) button(drivers, "使用 Turnip", false, v ->
                        launch(new StartupPolicy.Plan(StartupPolicy.TURNIP, false)));
                if (gpu.system) button(drivers, "使用系统 Vulkan", false, v ->
                        launch(new StartupPolicy.Plan(StartupPolicy.SYSTEM, false)));
            } else {
                button(row(), "重新检测", true, v -> probe());
            }
        }
        LinearLayout tools = row();
        if (!StartupSession.running) button(tools, "清理着色器缓存", false, v -> run(false));
        button(tools, "导出诊断报告", false, v -> run(true));
        status = label("存档和游戏数据不会被清理", 13, 0xff8fadc3);
    }

    private void run(boolean export) {
        if (busy) return;
        busy = true;
        String report = session.report(gpu == null ? "GPU 未识别" : gpu.details, issue);
        status.setText(export ? "正在导出…" : "正在清理…");
        worker.execute(() -> {
            String result;
            try {
                if (export) {
                    File root = getExternalFilesDir(null);
                    if (root == null) throw new IOException();
                    File file = new File(root, "graphics-report.txt");
                    try (FileOutputStream out = new FileOutputStream(file)) {
                        out.write(report.getBytes(StandardCharsets.UTF_8));
                    }
                    result = "已导出  " + file.getAbsolutePath();
                } else {
                    StartupSession.clearCaches(getFilesDir());
                    result = "已清理着色器缓存";
                }
            } catch (IOException | SecurityException e) {
                result = export ? "导出失败，请检查存储空间" : "缓存未完全清理";
            }
            final String text = result;
            ui.post(() -> {
                busy = false;
                if (isDestroyed()) return;
                status.setText(text);
                if (export && text.startsWith("已导出")) {
                    status.setText("已导出 graphics-report.txt  ·  点此分享报告");
                    status.setTextColor(0xff81e4f4);
                    status.setOnClickListener(v -> {
                        Intent intent = new Intent(Intent.ACTION_SEND).setType("text/plain")
                                .putExtra(Intent.EXTRA_TEXT, report);
                        startActivity(Intent.createChooser(intent, "分享图形诊断报告"));
                    });
                } else {
                    status.setOnClickListener(null);
                }
            });
        });
    }

    private int dp(int n) { return Math.round(n * getResources().getDisplayMetrics().density); }

    private TextView label(String text, int size, int color) {
        TextView t = new TextView(this);
        t.setText(text);
        t.setTextSize(size);
        t.setTextColor(color);
        t.setGravity(Gravity.CENTER);
        t.setPadding(0, dp(4), 0, dp(4));
        column.addView(t);
        return t;
    }

    private LinearLayout row() {
        LinearLayout line = new LinearLayout(this);
        line.setGravity(Gravity.CENTER);
        column.addView(line, new LinearLayout.LayoutParams(Math.min(dp(540),
                getResources().getDisplayMetrics().widthPixels - dp(44)), dp(56)));
        return line;
    }

    private void button(LinearLayout row, String text, boolean primary, View.OnClickListener click) {
        Button b = new Button(this);
        b.setText(text);
        b.setAllCaps(false);
        b.setTextSize(15);
        b.setTextColor(primary ? 0xff082032 : Color.WHITE);
        b.setPadding(dp(3), 0, dp(3), 0);
        GradientDrawable bg = new GradientDrawable();
        bg.setCornerRadius(dp(10));
        bg.setColor(primary ? 0xff81e4f4 : 0xff1b354e);
        b.setBackground(new android.graphics.drawable.RippleDrawable(
                android.content.res.ColorStateList.valueOf(0x55ffffff), bg, null));
        b.setOnClickListener(click);
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(0, dp(48), 1);
        lp.setMargins(dp(4), 0, dp(4), 0);
        row.addView(b, lp);
    }

    @Override protected void onDestroy() {
        stopProbe();
        worker.shutdown();
        super.onDestroy();
    }
}
