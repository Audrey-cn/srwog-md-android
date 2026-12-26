package dev.wie.ps4recomp;

import android.app.*;
import android.content.*;
import android.graphics.Color;
import android.net.Uri;
import android.widget.*;
import java.io.*;
import java.util.*;

final class PlayerTools {
    private static final int EXPORT = 621, IMPORT = 622;
    private static final int LIGHT = 0xffd8eeff, GOLD = 0xffffcf81;
    private static final String[] ROWS = {"内部分辨率", "各向异性过滤", "画面锐化", "着色器预热", "异步呈现"};
    private static final String[][] LABELS = {{"自动","720p","900p","1080p"},
            {"自动","关闭","2×","4×","8×","16×"}, {"自动","关闭","标准","增强"},
            {"自动","开启","关闭"}, {"自动","开启","关闭"}};
    private final StartupActivity a;
    private final SharedPreferences prefs;
    private final File root;
    private String exportSlot;
    private int frameLimit;
    private boolean choosingExport;
    private final SavePreview pending = new SavePreview();

    void close() { pending.close(a.worker); }

    boolean back() {
        SaveArchive candidate = pending.get();
        if (candidate == null || !a.canUpdate()) return false;
        cancel(candidate);
        return true;
    }

    private void cancel(SaveArchive candidate) {
        if (a.canUpdate() && pending.take(candidate))
            task("正在取消…", () -> { candidate.discard(); return "已取消导入"; });
    }
    private static volatile boolean transferring;

    PlayerTools(StartupActivity activity, SharedPreferences settings) {
        a = activity;
        prefs = settings;
        root = a.getExternalFilesDir(null);
    }

    static boolean busy() { return transferring; }

    private void header(String text) {
        a.column.removeAllViews();
        a.label(text, 22, Color.WHITE);
    }

    void buttons() {
        if (StartupSession.running) return;
        LinearLayout row = a.row();
        a.button(row, "画质与帧率", false, v -> { if (a.canUpdate()) graphics(); });
        a.button(row, "存档管理", false, v -> { if (a.canUpdate()) saves(""); });
    }

    void home(String message) {
        header("游戏设置");
        if (!message.isEmpty()) a.label(message, 15, GOLD);
        if (StartupSession.running) a.label("请存档并退出游戏后再修改设置", 16, LIGHT);
        else {
            buttons();
            locationButton();
            a.updates.runtimeEntry(false);
        }
        a.button(a.row(), "返回启动页", true, v -> a.returnToLauncher());
    }

    void locationButton() {
        boolean media = GameLocation.media(a);
        a.button(a.row(), "游戏数据位置  ·  " + (media ? "Android/media" : "默认目录"), false, v -> {
            if (!a.canUpdate()) return;
            File target = media ? root : GameLocation.shared(a);
            if (target == null) { home("目标存储不可用，请检查空间或切回默认目录"); return; }
            String change = GameArchive.ready(target) ? "目标目录已有游戏数据。" :
                    a.getString(R.string.local_game_archive).isEmpty()
                    ? "此位置暂无完整数据，请手动传输 guest_image.bin 和 app0 目录（含原始 sce_sys/param.sfo）。"
                    : "此位置暂无完整数据，切换后需要重新导入 GameData.zip。";
            confirm("切换游戏数据位置？", target.getPath() + "\n\n" + change
                    + "原目录保持不变，两个目录共用存档。Android/media 中的资源可能对其他应用可见。", () -> {
                if (!a.canUpdate()) return;
                if (!prefs.edit().putBoolean("mediaRoot", !media).commit()) home("无法保存位置");
                else a.returnToLauncher();
            });
        });
    }

    private void graphics() {
        try {
            GraphicsProfile profile = new GraphicsProfile(GameLocation.current(a));
            for (int i = 3; i <= 4; i++) {
                String value = prefs.getString(i == 3 ? "warmupOption" : "asyncOption", "");
                if (profile.selected[i] == 0 && !value.isEmpty())
                    profile.selected[i] = "1".equals(value) ? 1 : 2;
            }
            frameLimit = prefs.getInt("presentLimit", 0);
            render(profile, prefs.getBoolean("showFps", false));
        } catch (IOException e) { home("无法读取画质配置，请检查存储空间"); }
    }

    private void render(GraphicsProfile profile, boolean showFps) {
        header("画质与帧率");
        a.label("下次启动游戏生效  ·  兼容模式优先关闭预热和异步呈现", 13, LIGHT);
        LinearLayout presets = a.row();
        String[] names = {"自动","性能","均衡","高清"};
        int[][] choices = {{0,0,0},{1,2,1},{2,3,2},{3,4,1}};
        for (int i=0; i<names.length; i++) {
            final int n=i;
            boolean chosen = profile.selected[0] == choices[n][0] && profile.selected[1] == choices[n][1]
                    && profile.selected[2] == choices[n][2];
            a.button(presets, names[i], chosen, v -> {
                Arrays.fill(profile.selected,0);
                System.arraycopy(choices[n],0,profile.selected,0,3);
                render(profile,showFps);
            });
        }
        for (int i=0; i<6; i+=2) {
            LinearLayout line = a.row();
            for (int k=i; k<i+2; k++) {
                final int which = k;
                if (k == 5) {
                    a.button(line, "帧率显示  " + (showFps ? "开" : "关"), showFps, v -> render(profile,!showFps));
                } else {
                    a.button(line, ROWS[k] + "  " + LABELS[k][profile.selected[k]], false, v ->
                            new AlertDialog.Builder(a, android.R.style.Theme_Material_Dialog_Alert).setTitle(ROWS[which])
                                    .setSingleChoiceItems(LABELS[which], profile.selected[which], (box,index) -> {
                                        profile.selected[which] = index;
                                        box.dismiss();
                                        render(profile,showFps);
                                    }).setNegativeButton("取消", null).show());
                }
            }
        }
        if (new NativeUpdates(a).supportsFrameLimit()) {
            LinearLayout limits = a.row();
            for (int limit : new int[]{0, 30, 45, 60}) {
                a.button(limits, limit == 0 ? "原帧率" : limit + " FPS", limit == frameLimit, v -> {
                    frameLimit = limit;
                    render(profile, showFps);
                });
            }
        }
        LinearLayout actions = a.row();
        a.button(actions, "取消", false, v -> home(""));
        a.button(actions, "保存设置", true, v -> {
            if (!a.canUpdate()) return;
            try {
                profile.save();
                if (!prefs.edit().putBoolean("showFps", showFps).putInt("presentLimit", frameLimit)
                        .putString("warmupOption", GraphicsProfile.OPTIONS[3][profile.selected[3]])
                        .putString("asyncOption", GraphicsProfile.OPTIONS[4][profile.selected[4]]).commit())
                    throw new IOException();
                home("设置已保存，下次启动游戏生效");
            } catch (IOException e) { home("设置保存失败，请检查存储并重试"); }
        });
    }

    private void saves(String message) {
        header("存档管理");
        try {
            SaveArchive.recover(root);
            SaveArchive saves = new SaveArchive(root);
            List<String> slots = saves.slots();
            a.label("本机共 " + slots.size() + " 个存档  ·  支持月之民 Android 存档 ZIP", 14, LIGHT);
            if (!message.isEmpty()) a.label(message,15,GOLD);
            LinearLayout line = a.row();
            a.button(line, "导入存档 ZIP", true, v -> pick(IMPORT,null));
            if (!slots.isEmpty()) {
                a.button(line, "导出全部", false, v -> pick(EXPORT,null));
                a.button(a.row(), "选择单个存档导出", false, v ->
                    new AlertDialog.Builder(a, android.R.style.Theme_Material_Dialog_Alert).setTitle("选择存档").setItems(slots.toArray(new String[0]),
                        (box,index) -> pick(EXPORT,slots.get(index))).setNegativeButton("取消",null).show());
            }
            if (saves.backup.isDirectory()) a.button(a.row(), "恢复上次备份", false, v ->
                    confirm("恢复上次备份？", "将恢复到上次导入前的状态，当前存档会转为备份。", () ->
                        task("正在恢复备份…", () -> {
                            SaveArchive s = new SaveArchive(root);
                            s.commit(true,true);
                            return "已恢复备份";
                        })));
        } catch (IOException e) { a.label("存档目录不可用",15,GOLD); }
        a.button(a.row(), "返回设置", false, v -> home(""));
    }

    private void pick(int type, String slot) {
        if (!a.canUpdate()) return;
        choosingExport = type == EXPORT;
        exportSlot = slot;
        Intent intent = new Intent(type == EXPORT ? Intent.ACTION_CREATE_DOCUMENT : Intent.ACTION_OPEN_DOCUMENT)
                .addCategory(Intent.CATEGORY_OPENABLE).setType(type == EXPORT ? "application/zip" : "*/*");
        if (type == EXPORT) intent.putExtra(Intent.EXTRA_TITLE,
                (slot == null ? "MoonDwellers-" + System.currentTimeMillis() : slot) + ".zip");
        try { a.startActivityForResult(intent,type); }
        catch (ActivityNotFoundException e) { saves("系统文件选择器不可用"); }
    }

    private interface Operation { String run() throws IOException; }

    private void task(String title, Operation operation) {
        if (!a.canUpdate()) return;
        transferring = true;
        header(title);
        a.worker.execute(() -> {
            String result;
            try { result = operation.run(); }
            catch (SaveArchive.Changed error) {
                result = "存档已变化，未覆盖。请重新选择 ZIP 并核对冲突。";
            }
            catch (IOException | RuntimeException error) {
                result = "操作未完成，请检查存档格式、可用空间和文件权限";
            } finally { transferring = false; }
            String message = result;
            a.runOnUiThread(() -> {
                if (a.isDestroyed() || a.isFinishing()) return;
                if (message == null) preview();
                else saves(message);
            });
        });
    }

    void result(int request, int code, Intent data) {
        if (request != EXPORT && request != IMPORT) return;
        if (code != Activity.RESULT_OK || data == null || data.getData() == null) return;
        Uri uri = data.getData();
        if (!"content".equals(uri.getScheme())) return;
        if (request == EXPORT) {
            if (!choosingExport) { saves("请重新选择要导出的存档"); return; }
            choosingExport = false;
            String slot = exportSlot;
            task("正在导出存档…", () -> {
                try (OutputStream out = a.getContentResolver().openOutputStream(uri,"wt")) {
                    if (out == null) throw new IOException();
                    new SaveArchive(root).exportZip(out,slot);
                }
                return "存档已导出";
            });
        } else task("正在检查存档…", () -> {
            SaveArchive candidate = new SaveArchive(root);
            try (InputStream in = a.getContentResolver().openInputStream(uri)) {
                if (in == null) throw new IOException();
                candidate.preview(in);
            } catch (IOException | RuntimeException e) { candidate.discard(); throw e; }
            pending.offer(candidate);
            return null;
        });
    }

    private void confirm(String title, String message, Runnable yes) {
        new AlertDialog.Builder(a, android.R.style.Theme_Material_Dialog_Alert).setTitle(title).setMessage(message)
                .setNegativeButton("取消", null).setPositiveButton("确认", (box,which) -> yes.run()).show();
    }

    private void preview() {
        SaveArchive s = pending.get();
        if (s == null) return;
        header("确认导入");
        int add = s.count() - s.conflicts;
        a.label("新存档 " + add + " 个  ·  同名 " + s.conflicts + " 个" +
                (s.hasSystem() ? "  ·  包含系统档" : ""),16,LIGHT);
        if (s.conflicts > 0) a.label("将覆盖的同名存档（选择覆盖时）\n" + s.conflictNames(), 13, LIGHT);
        a.label("导入前自动备份当前存档，仅保留最近一次备份",14,GOLD);
        if (add > 0) a.button(a.row(), "仅导入新存档", true, v -> apply(s,false));
        if (s.conflicts > 0) a.button(a.row(), "导入并覆盖同名存档", false, v ->
                confirm("确认覆盖？","将替换 " + s.conflicts + " 个同名存档，其他存档保留。", () -> apply(s,true)));
        a.button(a.row(),"取消",false, v -> cancel(s));
    }

    private void apply(SaveArchive s, boolean overwrite) {
        if (!a.canUpdate() || !pending.take(s)) return;
        task("正在导入存档…", () -> {
            s.commit(false,overwrite);
            return "存档已导入";
        });
    }
}
