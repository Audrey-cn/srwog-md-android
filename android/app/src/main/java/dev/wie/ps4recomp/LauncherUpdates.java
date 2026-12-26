package dev.wie.ps4recomp;

import android.app.Activity;
import android.content.*;
import android.content.pm.*;
import android.graphics.Color;
import android.net.Uri;
import android.os.*;
import android.provider.Settings;
import android.widget.*;
import java.io.*;
import java.util.concurrent.*;


final class LauncherUpdates {
    private static final int NATIVE = 456, JSON = 452, APK = 453, PERMISSION = 454, INSTALL = 455;
    private static final long PERIOD = 6L * 3600000;
    private final StartupActivity a;
    private final UpdateStore store;
    private final NativeUpdates modules;
    private final Handler ui = new Handler(Looper.getMainLooper());
    private final ExecutorService network = Executors.newFixedThreadPool(2);
    private ReleaseFeed selected;
    private InstallerArtifact awaitingPermission;
    private volatile int epoch;
    private boolean closed;

    LauncherUpdates(StartupActivity a) {
        this.a = a;
        store = new UpdateStore(a);
        modules = new NativeUpdates(a);
        // The settings shortcut can offer an update without passing through start().
        if (!StartupSession.running) {
            store.prepare();
            modules.prepare();
        }
    }

    // Leave cleanup continuations queued. The invalid epoch prevents UI or slot changes.
    void close() { closed = true; epoch++; network.shutdown(); }
    private boolean current(int token) { return !closed && token == epoch && !a.isFinishing(); }

    void start(boolean manual, boolean updateMenu, boolean runtimeMenu) {
        if (runtimeMenu) { runtime(); return; }
        if (updateMenu) { panel(""); return; }
        InstallerArtifact.clean(a.getCacheDir());
        if (manual) { a.begin(); return; }
        if (!ReleaseFeed.enabled()) { normalStart(); return; }
        long elapsed = System.currentTimeMillis() - store.prefs.getLong("lastAttempt", 0);
        if (!store.prefs.getBoolean("automatic", true) || (elapsed >= 0 && elapsed < PERIOD)) {
            decide(false, "");
        } else check(false, null);
    }

    private void title(String heading) {
        a.column.removeAllViews();
        a.label("月之民   /   " + store.version, 14, 0xff81e4f4);
        a.label(heading, 23, Color.WHITE);
    }

    // On the first normal launch of an upgrade, show the environment next
    // to Play. Subsequent launches keep the direct path into the game.
    private void normalStart() {
        if (store.prefs.getInt("welcomeCode", 0) == store.code || StartupSession.running) {
            a.begin();
            return;
        }
        store.prefs.edit().putInt("welcomeCode", store.code).apply();
        if (!GameArchive.ready(GameLocation.current(a)) || store.prefs.getInt("failures", 0) > 0) {
            a.begin();
            return;
        }
        title("游戏数据已就绪");
        a.label(modules.status(), 16, 0xff81e4f4);
        a.label("可直接启动游戏。遇到闪退时，请检查运行环境更新。", 14, 0xffd8eeff);
        a.button(a.row(), "启动游戏", true, v -> a.begin());
        runtimeEntry(false);
        a.tools.buttons();
        a.button(a.row(), "更新与反馈", false, v -> panel(""));
    }

    void runtimeEntry(boolean primary) {
        if (!ReleaseFeed.enabled()) return;
        ReleaseFeed cached = store.get("latest");
        boolean ready = modules.available(cached);
        String text = ready ? "下载运行环境 · 第 " + cached.bundle.revision + " 版" : "下载运行环境";
        a.button(a.row(), text, primary || ready, v -> {
            if (a.canUpdate()) runtime();
        });
    }

    private void runtime() {
        if (!ReleaseFeed.enabled()) { panel("此版本未配置更新渠道"); return; }
        if (StartupSession.running) { panel("请先存档并退出游戏，再更新运行环境"); return; }
        ReleaseFeed cached = store.get("latest");
        if (modules.available(cached)) offerNative(cached);
        else check(true, null, true);
    }

    void panel(String message) { panel(message, false); }

    private void panel(String message, boolean readyToPlay) {
        epoch++;
        title("更新与反馈");
        ReleaseFeed active = store.active();
        int bad = store.prefs.getInt("rolledBack", 0);
        a.label("当前配置  " + (active == null ? "内置" : "第 " + active.revision + " 版")
                + (bad > 0 ? "  ·  第 " + bad + " 版启动失败，已回退" : ""), 15, 0xffd8eeff);
        a.label(modules.status(), 14, 0xff81e4f4);
        if (!message.isEmpty()) a.label(message, 15, 0xffffcf81);
        if (readyToPlay) a.button(a.row(), "返回启动页", true, v -> a.begin());
        else if (!StartupSession.running) runtimeEntry(true);
        LinearLayout line = a.row();
        if (ReleaseFeed.enabled()) {
            a.button(line, "检查更新", false, v -> check(true, null));
            a.button(line, "离线导入清单", false, v -> pick(JSON));
        } else a.label("此版本未配置更新渠道，使用内置运行环境", 14, 0xff81e4f4);
        ReleaseFeed cached = store.get("latest");
        if (cached != null && cached.code > store.code)
            a.button(a.row(), "查看新版 " + cached.name, true, v -> offer(cached));
        if (modules.active() && !StartupSession.running)
            a.button(a.row(), "恢复内置运行库与驱动", false, v ->
                    new android.app.AlertDialog.Builder(a).setTitle("恢复内置版本？")
                    .setMessage("下次启动将使用安装包内置版本，保留游戏数据和存档。")
                    .setNegativeButton("取消", null).setPositiveButton("恢复", (box, which) -> {
                        modules.restoreBundled();
                        panel("已选择内置版本");
                    }).show());
        a.tools.buttons();
        boolean auto = store.prefs.getBoolean("automatic", true);
        line = a.row();
        if (ReleaseFeed.enabled()) a.button(line, "自动检查  " + (auto ? "开" : "关"), false, v -> {
            store.prefs.edit().putBoolean("automatic", !auto).apply();
            panel("");
        });
        a.button(line, "反馈问题", false, v -> a.feedback());
        if (!readyToPlay) a.button(a.row(), "返回启动页", false, v -> a.begin());
        if (ReleaseFeed.enabled()) a.label("热更新在下次启动生效，保留游戏数据和存档", 13, 0xff8fadc3);
    }

    private void pick(int request) {
        try {
            a.startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT)
                    .addCategory(Intent.CATEGORY_OPENABLE).setType("*/*"), request);
        } catch (ActivityNotFoundException e) { panel("未找到系统文件选择器"); }
    }

    void result(int request, int result, Intent data) {
        if (request == PERMISSION) {
            InstallerArtifact artifact = awaitingPermission;
            awaitingPermission = null;
            if (artifact != null && a.getPackageManager().canRequestPackageInstalls())
                install(artifact);
            else panel("未安装更新，仍保留原版本");
        } else if (request == INSTALL) {
            panel(result == Activity.RESULT_OK ? "更新已安装" : "安装取消或未完成，仍可使用原版本");
        } else if (request == JSON || request == APK || request == NATIVE) {
            Uri uri = data == null ? null : data.getData();
            if (result != Activity.RESULT_OK || uri == null || !"content".equals(uri.getScheme())) return;
            if (request == JSON) check(true, uri);
            else if (request == NATIVE) {
                ReleaseFeed current = store.get("latest");
                if (modules.available(current)) downloadNative(current, uri);
                else panel("此更新已失效，请重新检查");
            } else if (selected != null) download(selected, uri);
        }
    }

    private void check(boolean manual, Uri uri) { check(manual, uri, false); }

    private void check(boolean manual, Uri uri, boolean runtimeOnly) {
        int token = ++epoch;
        title(runtimeOnly ? "正在检查运行环境…" : uri == null ? "正在检查更新…" : "正在验证清单…");
        if (runtimeOnly) {
            a.label(modules.status(), 16, 0xff81e4f4);
            a.button(a.row(), "离线导入清单", false, v -> {
                panel("请选择 update.json，再选择对应的 ZIP 文件");
                pick(JSON);
            });
        }
        if (!manual) store.prefs.edit().putLong("lastAttempt", System.currentTimeMillis()).apply();
        a.button(a.row(), manual ? "取消" : "跳过检查", false, v -> {
            if (manual) panel(""); else { epoch++; a.begin(); }
        });
        if (!manual) ui.postDelayed(() -> {
            if (current(token)) { epoch++; decide(false, ""); }
        }, 1600);
        network.execute(() -> {
            ReleaseFeed found = null;
            String error = "";
            try {
                String raw;
                if (uri == null) raw = ReleaseFeed.fetch();
                else try (InputStream input = a.getContentResolver().openInputStream(uri)) {
                    raw = ReleaseFeed.read(input);
                }
                found = new ReleaseFeed(raw, store.app);
            } catch (FileNotFoundException missing) {
                error = uri == null ? "暂未发布在线更新清单" : "无法打开文件";
            } catch (Exception ex) {
                error = "无法获取或验证更新清单，已保留当前版本";
            }
            ReleaseFeed f = found;
            String reason = error;
            ui.post(() -> {
                // A slow automatic check may cache the signed offer, never switch live settings mid-game.
                if (!current(token)) {
                    if (!closed && !manual && f != null && store.prefs.getBoolean("automatic", true))
                        store.prefs.edit().putString("delayed", f.raw).apply();
                    return;
                }
                epoch++;
                if (f != null && StartupSession.running) {
                    store.prefs.edit().putString("delayed", f.raw).apply();
                    panel("游戏运行中，已暂存清单，下次启动时检查");
                    return;
                }
                if (f != null) try { store.accept(f); }
                catch (Exception invalid) { decide(manual, "版本过旧或清单冲突，未应用"); return; }
                if (runtimeOnly && f != null && f.code <= store.code && !modules.available(f)) {
                    panel("当前没有可用的新运行环境，无需重复下载", true);
                } else decide(manual, reason);
            });
        });
    }

    private void decide(boolean manual, String error) {
        if (!error.isEmpty() && manual) { panel(error); return; }
        ReleaseFeed f = store.get("latest");
        if (f != null && f.code > store.code && (manual || f.code != store.prefs.getInt("later", 0)))
            offer(f);
        else if (modules.available(f) && (manual || f.bundle.revision != store.prefs.getInt("hotLater", 0)))
            offerNative(f);
        else if (!manual) normalStart();
        else if (f != null && f.revision == store.prefs.getInt("rolledBack", 0)) panel("试用此配置时启动失败，已保留回退版本");
        else panel(f != null && f.applies(store.code) ? "已检查更新，当前配置将在下次进入游戏时使用" :
                "此清单没有适用的更新");
    }

    private void offerNative(ReleaseFeed feed) { offerNative(feed, ""); }

    private void offerNative(ReleaseFeed feed, String warning) {
        NativeBundle bundle = feed.bundle;
        title("下载运行环境 · 第 " + bundle.revision + " 版");
        if (!warning.isEmpty()) a.label(warning, 14, 0xffffcf81);
        a.label(feed.notes, 15, 0xffd8eeff);
        a.label(String.format(java.util.Locale.ROOT, "%.1f MB  ·  免安装，下次启动生效，启动失败自动回退",
                bundle.size / 1e6), 14, 0xff81e4f4);
        if (StartupSession.running) a.label("请先存档并退出游戏", 15, 0xffffcf81);
        else {
            LinearLayout line = a.row();
            if (!bundle.url.isEmpty()) a.button(line, "下载运行环境", true, v -> downloadNative(feed, null));
            a.button(line, "选择本地更新包", false, v -> pick(NATIVE));
        }
        a.button(a.row(), "稍后更新", false, v -> {
            store.prefs.edit().putInt("hotLater", bundle.revision).apply();
            a.begin();
        });
    }

    private void downloadNative(ReleaseFeed feed, Uri uri) {
        if (StartupSession.running || !modules.available(feed)) { panel("请退出游戏并重新检查"); return; }
        NativeBundle bundle = feed.bundle;
        int token = ++epoch;
        title(uri == null ? "正在下载运行环境" : "正在校验本地运行环境");
        TextView progress = a.label("0%", 18, 0xff81e4f4);
        a.button(a.row(), "取消", false, v -> panel("已取消，保留原版本。再次下载将尝试续传"));
        network.execute(() -> {
            File verified = null;
            try {
                ReleaseFeed.Progress notify = percent -> {
                    if (epoch != token) throw new CancellationException();
                    ui.post(() -> { if (current(token)) progress.setText(percent == 100 ?
                            "正在验证文件…" : percent + "%"); });
                };
                if (uri == null) verified = UpdateTransfer.download(a.getCacheDir(), bundle.url, bundle.mirror,
                        bundle.size, bundle.hash, notify, (url,offset) -> ReleaseFeed.open(url,15000,offset));
                File ready = null;
                try (InputStream input = uri == null ? new FileInputStream(verified) : a.getContentResolver().openInputStream(uri)) {
                    ready = modules.stage(feed, input, uri == null ? n -> {
                        if (epoch != token) throw new CancellationException();
                    } : notify);
                } catch (Exception failure) {
                    NativeUpdates.discard(ready);
                    throw failure;
                }
                File staged = ready;
                ui.post(() -> {
                    if (!current(token)) { NativeUpdates.discard(staged); return; }
                    try {
                        modules.activate(feed, staged);
                        panel("运行环境已就绪，下次启动生效", true);
                    } catch (IOException failure) {
                        NativeUpdates.discard(staged);
                        panel("热更新未启用，请检查存储空间并重新检查更新");
                    }
                });
            } catch (Exception failure) {
                ui.post(() -> {
                    if (current(token)) offerNative(feed, "下载或校验失败，已保留原版本。再次下载将尝试续传，也可选择本地 ZIP。");
                });
            } finally { if (verified != null) verified.delete(); }
        });
    }

    private void offer(ReleaseFeed f) {
        selected = f;
        title("发现新版 " + f.name);
        a.label(f.notes, 16, 0xffd8eeff);
        a.label(String.format(java.util.Locale.ROOT, "%.1f MB  ·  保留游戏数据与存档", f.size / 1e6), 14, 0xff81e4f4);
        if (StartupSession.running) a.label("请先存档并退出游戏，再安装启动器更新", 16, 0xffffcf81);
        else {
            LinearLayout line = a.row();
            if (!f.url.isEmpty()) a.button(line, "立即更新", true, v -> download(f, null));
            a.button(line, "选择本地 APK", false, v -> pick(APK));
        }
        a.button(a.row(), "稍后更新", false, v -> {
            store.prefs.edit().putInt("later", f.code).apply();
            a.begin();
        });
        a.button(a.row(), "反馈问题", false, v -> a.feedback());
    }

    private void download(ReleaseFeed feed, Uri uri) {
        if (StartupSession.running) { offer(feed); return; }
        int token = ++epoch;
        title(uri == null ? "正在下载启动器" : "正在验证安装包");
        TextView progress = a.label("0%", 18, 0xff81e4f4);
        a.button(a.row(), "取消", false, v -> { epoch++; offer(feed); });
        network.execute(() -> {
            File part = null;
            try {
                ReleaseFeed.Progress notify = p -> {
                    if (epoch != token) throw new CancellationException();
                    ui.post(() -> { if (current(token)) progress.setText(p + "%"); });
                };
                if (uri == null) {
                    part = UpdateTransfer.download(a.getCacheDir(), feed.url, feed.mirror, feed.size, feed.hash,
                            notify, (url,offset) -> ReleaseFeed.open(url,15000,offset));
                } else {
                    part = File.createTempFile("launcher-", ".apk", a.getCacheDir());
                    try (InputStream in = a.getContentResolver().openInputStream(uri);
                         FileOutputStream out = new FileOutputStream(part)) {
                        feed.copyVerified(in, out, notify);
                        out.getFD().sync();
                    }
                }
                InstallerArtifact artifact = new InstallerArtifact(a.getCacheDir(),part,feed);
                ui.post(() -> {
                    if (!current(token)) { artifact.file.delete(); return; }
                    install(artifact);
                });
            } catch (Exception ex) {
                if (part != null) part.delete();
                ui.post(() -> { if (current(token)) panel("下载或安装包校验失败，未安装。可重试或选择本地 APK"); });
            }
        });
    }

    private void checkApk(File file, ReleaseFeed feed) throws Exception {
        PackageManager pm = a.getPackageManager();
        PackageInfo info = pm.getPackageArchiveInfo(file.getAbsolutePath(), PackageManager.GET_SIGNATURES);
        PackageInfo installed = pm.getPackageInfo(store.app, PackageManager.GET_SIGNATURES);
        if (info == null || !store.app.equals(info.packageName) || info.versionCode != feed.code ||
                info.versionCode <= installed.versionCode || !feed.name.equals(info.versionName) ||
                info.signatures == null || info.signatures.length != 1 ||
                !java.util.Arrays.equals(info.signatures, installed.signatures)) throw new IOException();
    }

    private void install(InstallerArtifact artifact) {
        if (StartupSession.running || awaitingPermission != null) { panel("请退出游戏后重新更新"); return; }
        int token = ++epoch;
        title("正在确认安装包…");
        network.execute(() -> {
            try {
                artifact.verify();
                checkApk(artifact.file,artifact.feed);
                ui.post(() -> {
                    if (!current(token)) return;
                    if (StartupSession.running) { panel("游戏运行中，已取消安装"); return; }
                    try {
                        if (!a.getPackageManager().canRequestPackageInstalls()) {
                            awaitingPermission = artifact;
                            a.startActivityForResult(new Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES,
                                    Uri.parse("package:" + store.app)), PERMISSION);
                            return;
                        }
                        a.startActivityForResult(new Intent(Intent.ACTION_INSTALL_PACKAGE)
                                .setDataAndType(UpdateProvider.uri(a,artifact.file), "application/vnd.android.package-archive")
                                .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
                                .putExtra(Intent.EXTRA_RETURN_RESULT, true), INSTALL);
                    } catch (RuntimeException e) {
                        awaitingPermission = null;
                        panel("无法打开系统安装界面，可手动覆盖安装签名一致的 APK");
                    }
                });
            } catch (Exception invalid) {
                artifact.file.delete();
                ui.post(() -> { if (current(token)) panel("安装包已失效，请重新下载"); });
            }
        });
    }
}
