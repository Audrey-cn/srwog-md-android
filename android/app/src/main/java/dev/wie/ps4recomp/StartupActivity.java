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
    final ExecutorService worker = Executors.newSingleThreadExecutor();
    private StartupSession session;
    private StartupPolicy gpu;
    private boolean bound, busy, manual, foreground;
    private String issue = "";
    LinearLayout column;
    LauncherUpdates updates;
    PlayerTools tools;
    private static final String SETTINGS = "dev.wie.ps4recomp.SETTINGS";
    private TextView status;
    private StartupPolicy.Plan deferred;
    private static final String RUNTIME = "dev.wie.ps4recomp.RUNTIME";
    private static final String UPDATES = "dev.wie.ps4recomp.UPDATES";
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
    private static final int REQUEST_DATA = 403;
    private boolean importing;
    private String archiveHash;
    private long archiveSize;
    private File gameRoot;

    private boolean needsData() {
        return archiveHash != null && !GameArchive.ready(gameRoot);
    }

    void begin() {
        String pair = getString(R.string.local_game_archive);
        if (StartupSession.running) { probe(); return; }
        gameRoot = GameLocation.current(this);
        if (pair.isEmpty()) {
            if (GameArchive.ready(gameRoot)) probe();
            else showImport("");
            return;
        }
        String[] fields = pair.split(" ");
        archiveHash = fields[0];
        archiveSize = Long.parseLong(fields[1]);
        if (gameRoot == null) { showImport("无法访问应用存储，请检查设备空间后重试"); return; }
        if (needsData()) {
            busy = true;
            label("正在检查游戏数据…", 18, 0xffd8eeff);
            worker.execute(() -> {
                try { GameArchive.recover(gameRoot); } catch (IOException ignored) {}
                ui.post(() -> {
                    if (isDestroyed() || isFinishing()) return;
                    busy = false;
                    if (needsData()) showImport("");
                    else probe();
                });
            });
        } else probe();
    }

    private void showImport(String error) {
        column.removeAllViews();
        label("月之民   /   首次安装", 14, 0xff81e4f4);
        label("导入游戏数据", 26, Color.WHITE).setTypeface(Typeface.DEFAULT_BOLD);
        updates.runtimeEntry(false);
        tools.buttons();
        if (archiveHash == null) {
            label("此版本需手动传输游戏数据。请将 guest_image.bin 和 app0 目录放到以下位置，再重新检查。", 16, 0xffd8eeff);
            label(gameRoot == null ? "应用存储不可用" : gameRoot.getAbsolutePath(), 14, 0xff81e4f4);
            label("请保留 app0/sce_sys/param.sfo 原文件，否则无法识别对应的存档目录。", 14, 0xffffcf81);
            button(row(), "重新检查", true, v -> begin());
            tools.locationButton();
            actions();
            return;
        }
        label("解压外层安装包，选择其中的 GameData.zip。\n请保留数据包原样，无需再次解压。", 16, 0xffd8eeff);
        label("请预留 8 GB 可用空间  ·  导入期间请保持此页面打开", 13, 0xffaccade);
        if (!error.isEmpty()) label(error, 15, 0xffffcf81);
        button(row(), gameRoot == null ? "重新检查存储" : "选择 GameData.zip", true, v -> {
            if (gameRoot == null) { begin(); return; }
            Intent select = new Intent(Intent.ACTION_OPEN_DOCUMENT)
                    .addCategory(Intent.CATEGORY_OPENABLE).setType("*/*");
            try { startActivityForResult(select, REQUEST_DATA); }
            catch (ActivityNotFoundException e) { showImport("未找到系统文件选择器"); }
        });
        tools.locationButton();
        actions();
    }

    @Override protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (tools != null) tools.result(requestCode, resultCode, data);
        if (updates != null) updates.result(requestCode, resultCode, data);
        if (requestCode != REQUEST_DATA || resultCode != RESULT_OK || data == null ||
                data.getData() == null || busy || !needsData()) return;
        android.net.Uri uri = data.getData();
        if (!"content".equals(uri.getScheme())) { showImport("请通过系统文件选择器选择数据包"); return; }
        busy = importing = true;
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        column.removeAllViews();
        label("正在导入游戏数据", 23, Color.WHITE).setTypeface(Typeface.DEFAULT_BOLD);
        ProgressBar bar = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
        bar.setMax(1000);
        row().addView(bar, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, dp(12)));
        TextView progress = label("正在读取 GameData.zip…", 16, 0xff81e4f4);
        label("请保持此页面打开，完成后会自动检查图形设备", 14, 0xffaccade);
        worker.execute(() -> {
            String error = "";
            try (InputStream stream = getContentResolver().openInputStream(uri)) {
                if (stream == null) throw new IOException();
                GameArchive.install(stream, gameRoot, archiveHash, archiveSize, done -> ui.post(() -> {
                    if (isDestroyed() || !importing) return;
                    int fraction = (int) Math.min(999L, done * 1000 / archiveSize);
                    bar.setProgress(fraction);
                    progress.setText((fraction / 10) + "%   ·   " + (done >> 20) + " / "
                            + (archiveSize >> 20) + " MiB");
                }));
            } catch (GameArchive.ExistingData e) {
                error = "检测到已有的不完整数据。为防止覆盖，请先备份并检查原数据目录。";
            } catch (GameArchive.NoSpace e) {
                error = "空间不足，请腾出至少 8 GB 后重试";
            } catch (GameArchive.BadData | java.util.zip.ZipException | EOFException e) {
                error = "数据包不匹配或已损坏，请选择同一安装包内的 GameData.zip";
            } catch (IOException | RuntimeException e) {
                error = "无法读取或写入数据，请检查文件和剩余空间后重试";
            }
            final String message = error;
            ui.post(() -> {
                if (isDestroyed() || isFinishing()) return;
                busy = importing = false;
                getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
                if (!message.isEmpty()) showImport(message);
                else probe();
            });
        });
    }

    private final Runnable timeout = () -> checked("驱动检测超时");

    @Override public void onCreate(Bundle saved) {
        super.onCreate(saved);
        session = new StartupSession(this);
        boolean updateMenu = UPDATES.equals(getIntent().getAction());
        boolean runtimeMenu = RUNTIME.equals(getIntent().getAction());
        boolean settings = SETTINGS.equals(getIntent().getAction());
        manual = settings || runtimeMenu || updateMenu || DIAGNOSTICS.equals(getIntent().getAction());
        if (StartupSession.running && !manual) { enterGame(); return; }
        session.reconcile();
        try {
            android.content.pm.ShortcutManager shortcuts = getSystemService(android.content.pm.ShortcutManager.class);
            int capacity = shortcuts == null ? 0 : Math.min(4, shortcuts.getMaxShortcutCountPerActivity());
            if (capacity > 0) {
                java.util.List<android.content.pm.ShortcutInfo> menu = java.util.Arrays.asList(
                    new android.content.pm.ShortcutInfo.Builder(this, "runtime")
                        .setShortLabel("下载运行环境")
                        .setIcon(android.graphics.drawable.Icon.createWithResource(this, android.R.drawable.stat_sys_download))
                        .setIntent(new Intent(this, StartupActivity.class).setAction(RUNTIME))
                        .build(),
                    new android.content.pm.ShortcutInfo.Builder(this, "settings")
                        .setShortLabel("画质与存档")
                        .setIcon(android.graphics.drawable.Icon.createWithResource(this, android.R.drawable.ic_menu_preferences))
                        .setIntent(new Intent(this, StartupActivity.class).setAction(SETTINGS))
                        .build(),
                    new android.content.pm.ShortcutInfo.Builder(this, "updates")
                        .setShortLabel(ReleaseFeed.enabled() ? "更新与反馈" : "反馈问题")
                        .setIcon(android.graphics.drawable.Icon.createWithResource(this, android.R.drawable.ic_popup_sync))
                        .setIntent(new Intent(this, StartupActivity.class).setAction(UPDATES))
                        .build(),
                    new android.content.pm.ShortcutInfo.Builder(this, "graphics")
                        .setShortLabel("图形与启动")
                        .setIcon(android.graphics.drawable.Icon.createWithResource(this, android.R.drawable.ic_menu_manage))
                        .setIntent(new Intent(this, StartupActivity.class).setAction(DIAGNOSTICS))
                        .build());
                int start = ReleaseFeed.enabled() ? 0 : 1;
                java.util.List<android.content.pm.ShortcutInfo> wanted =
                        menu.subList(start,Math.min(start+capacity,menu.size()));
                java.util.List<android.content.pm.ShortcutInfo> have = shortcuts.getDynamicShortcuts();
                if (have.size()!=wanted.size() || !have.stream().allMatch(item ->
                        wanted.stream().anyMatch(entry -> entry.getId().equals(item.getId())
                                && entry.getShortLabel().equals(item.getShortLabel()))))
                    shortcuts.setDynamicShortcuts(wanted);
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
        updates = new LauncherUpdates(this);
        tools = new PlayerTools(this, session.prefs);
        if (PlayerTools.busy()) { label("正在处理存档，请稍后重新打开", 16, Color.WHITE); return; }
        if (settings) tools.home("");
        else updates.start(manual, updateMenu, runtimeMenu);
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
        String unsupported = CpuRuntime.blocked(this);
        if (!unsupported.isEmpty()) { show(unsupported); return; }
        if (gpu.preferred.isEmpty()) { show("系统驱动缺少  " + gpu.missing); return; }
        if (StartupSession.running) { show("游戏运行中，退出游戏后可更改驱动"); return; }
        StartupPolicy.Plan plan = session.auto(gpu);
        if (plan == null) { show("连续启动失败，请选择恢复方式"); return; }
        if (manual) { show("选择图形配置并启动游戏"); return; }
        launch(plan);
    }

    private void launch(StartupPolicy.Plan plan) {
        if (PlayerTools.busy() || busy || StartupSession.running || gpu == null || !gpu.supports(plan.driver)) return;
        if (!foreground) { deferred = plan; return; }
        busy = true;
        try {
            if (!GameArchive.ready(GameLocation.current(this))) {
                busy = false;
                begin();
                return;
            }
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
        if (!StartupSession.running) updates.runtimeEntry(true);
        tools.buttons();
        if (gpu != null) label(gpu.details, 13, 0xffaccade);
        label(CpuRuntime.details(this), 12, 0xffaccade);
        if (session.failures() > 0)
            label("连续失败 " + session.failures() + " 次  ·  " + session.value("stage"), 14, 0xfff5ad95);
        if (!StartupSession.running) {
            if (gpu != null && !gpu.preferred.isEmpty() && CpuRuntime.blocked(this).isEmpty()) {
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
        actions();
        status = label("存档和游戏数据不会被清理", 13, 0xff8fadc3);
    }

    void returnToLauncher() { manual = true; begin(); }

    boolean canUpdate() { return !PlayerTools.busy() && !busy && !bound && !StartupSession.running; }

    private void actions() {
        LinearLayout actions = row();
        button(actions, "检查与更新", false, v -> { if (!busy) updates.panel(""); });
        button(actions, "反馈问题", false, v -> { if (!busy) feedback(); });
    }

    void feedback() {
        String current = gpu == null ? "尚无当前图形检测结果" : gpu.details;
        if (gpu == null && !session.value("probe").isEmpty()) {
            try { current = "上次检测  " + new StartupPolicy(session.value("probe"), false).details; }
            catch (IllegalArgumentException ignored) {}
        }
        String report = session.report(current, issue);
        worker.execute(() -> {
            String frames = session.crashFrames();
            ui.post(() -> {
                if (!isDestroyed() && !isFinishing()) Feedback.open(this, report + frames);
            });
        });
    }

    private void run(boolean export) {
        if (busy) return;
        busy = true;
        String summary = session.report(gpu == null ? "GPU 未识别" : gpu.details, issue);
        status.setText(export ? "正在导出…" : "正在清理…");
        worker.execute(() -> {
            String result;
            String report = export ? summary + session.crashFrames() : summary;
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

    TextView label(String text, int size, int color) {
        TextView t = new TextView(this);
        t.setText(text);
        t.setTextSize(size);
        t.setTextColor(color);
        t.setGravity(Gravity.CENTER);
        t.setPadding(0, dp(4), 0, dp(4));
        column.addView(t);
        return t;
    }

    LinearLayout row() {
        LinearLayout line = new LinearLayout(this);
        line.setGravity(Gravity.CENTER);
        column.addView(line, new LinearLayout.LayoutParams(Math.min(dp(540),
                getResources().getDisplayMetrics().widthPixels - dp(44)), dp(56)));
        return line;
    }

    void button(LinearLayout row, String text, boolean primary, View.OnClickListener click) {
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

    @Override public void onBackPressed() {
        if (tools == null || !tools.back()) super.onBackPressed();
    }

    @Override protected void onDestroy() {
        if (tools != null) tools.close();
        stopProbe();
        if (updates != null) updates.close();
        worker.shutdown();
        super.onDestroy();
    }
}
