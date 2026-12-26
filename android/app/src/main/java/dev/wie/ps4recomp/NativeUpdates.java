package dev.wie.ps4recomp;

import android.content.Context;
import android.content.SharedPreferences;
import java.io.*;
import java.nio.file.Files;
import java.nio.file.LinkOption;

/** The launcher owns two slots: the active signed snapshot and its known-good fallback. */
final class NativeUpdates {
    private final File filesDir, cacheDir;
    private static final String INCOMING = "incoming-" + java.util.UUID.randomUUID() + "-";
    private final UpdateStore store;
    private final SharedPreferences prefs;
    private final File root;
    private static final String LIVE = "hotLive", PREVIOUS = "hotPrevious", MAX = "hotMax";
    private static final int BASELINE = 6;

    NativeUpdates(Context context) {
        this(new UpdateStore(context), context.getNoBackupFilesDir(), context.getFilesDir(), context.getCacheDir());
    }

    NativeUpdates(UpdateStore store, File privateDir, File filesDir, File cacheDir) {
        this.store = store;
        this.filesDir = filesDir;
        this.cacheDir = cacheDir;
        prefs = store.prefs;
        root = new File(privateDir, "native-updates");
    }

    private String incoming(NativeBundle bundle) {
        return INCOMING + bundle.revision + "-" + bundle.hash + "-";
    }

    private File slot(int revision) { return new File(root, "v" + store.code + "-" + revision); }

    private ReleaseFeed read(String key) {
        ReleaseFeed f = store.get(key);
        return matching(f) ? f : null;
    }

    private boolean matching(ReleaseFeed f) {
        return f != null && f.bundle != null && f.code == store.code && store.version.equals(f.name)
                && f.applies(store.code);
    }

    boolean available(ReleaseFeed f) {
        return matching(f) && f.bundle.revision > prefs.getInt(MAX, BASELINE);
    }

    boolean active() { return read(LIVE) != null; }

    boolean supportsFrameLimit() {
        ReleaseFeed live = read(LIVE);
        return live != null && live.bundle.frameLimit;
    }

    String status() {
        ReleaseFeed f = read(LIVE);
        int failed = prefs.getInt("hotFailed", 0);
        return "运行环境  " + (f == null ? "内置第 " + BASELINE + " 版" : "第 " + f.bundle.revision + " 版")
                + (prefs.getBoolean("hotTrial", false) ? " · 待验证" : "")
                + (failed > 0 ? " · 已回退第 " + failed + " 版" : "");
    }

    void prepare() {
        if (StartupSession.running) return;
        if (prefs.getInt("hotCode", 0) != store.code)
            prefs.edit().putInt("hotCode", store.code).remove(LIVE).remove(PREVIOUS).remove(MAX)
                    .remove("hotTrial").remove("hotFailed").remove("hotLater").commit();
        ReleaseFeed live = read(LIVE), prior = read(PREVIOUS);
        if (Files.isSymbolicLink(root.toPath())) return;
        File[] files = root.listFiles();
        if (files == null) return;
        for (File dir : files) {
            // Another Activity in this process may still be staging an update.
            if (dir.getName().startsWith("incoming-") && !dir.getName().startsWith(INCOMING))
                discard(dir);
            if (dir.getName().matches("v[0-9]+-[0-9]+") &&
                    (live == null || !dir.equals(slot(live.bundle.revision))) &&
                    (prior == null || !dir.equals(slot(prior.bundle.revision)))) discard(dir);
        }
    }

    static void discard(File dir) {
        if (dir == null || Files.isSymbolicLink(dir.toPath())) return;
        for (String name : NativeBundle.NAMES) new File(dir, name).delete();
        new File(dir, "snapshot.zip").delete();
        dir.delete();
    }

    // Background work cannot switch the live slot. Only the foreground token
    // that requested this download can promote its fully verified directory.
    File stage(ReleaseFeed feed, InputStream in, ReleaseFeed.Progress progress) throws Exception {
        if (!available(feed)) throw new IOException("Incompatible update");
        if (Files.isSymbolicLink(root.toPath()) || (!root.isDirectory() && !root.mkdirs())) throw new IOException("Storage unavailable");
        NativeBundle bundle = feed.bundle;
        File dir = Files.createTempDirectory(root.toPath(), incoming(bundle)).toFile();
        File archive = new File(dir,"snapshot.zip");
        try {
            try (FileOutputStream output = new FileOutputStream(archive)) {
                ReleaseFeed.verify(in, output, bundle.size, bundle.hash, progress);
            }
            bundle.unpack(archive, dir);
            for (String name : NativeBundle.NAMES) bundle.verifyFile(dir,name);
            Files.delete(archive.toPath());
            return dir;
        } catch (Exception bad) {
            discard(dir);
            throw bad;
        }
    }

    void activate(ReleaseFeed feed, File dir) throws IOException {
        ReleaseFeed current = store.get("latest");
        if (StartupSession.running || current == null || !current.raw.equals(feed.raw) ||
                !available(feed) || !root.equals(dir.getParentFile()) || !dir.getName().startsWith(incoming(feed.bundle))
                || Files.isSymbolicLink(dir.toPath())) throw new IOException("Stale update");
        File target = slot(feed.bundle.revision);
        if (!dir.renameTo(target)) throw new IOException("Cannot promote");
        SharedPreferences.Editor edit = prefs.edit();
        if (!prefs.getBoolean("hotTrial", false)) edit.putString(PREVIOUS, prefs.getString(LIVE, ""));
        if (!edit.putString(LIVE, feed.raw).putInt(MAX, feed.bundle.revision).putBoolean("hotTrial", true)
                .remove("hotFailed").remove("failures").remove("failed").remove("stable").remove("safe")
                .commit()) throw new IOException("Persistence");
    }

    static SharedPreferences.Editor confirm(SharedPreferences.Editor edit) {
        return edit.remove("hotTrial").remove("hotPrevious").remove("trial").remove("previous");
    }

    static void rollback(SharedPreferences prefs, SharedPreferences.Editor edit) {
        if (prefs.getBoolean("hotTrial", false))
            edit.putString(LIVE, prefs.getString(PREVIOUS, "")).remove(PREVIOUS)
                    .putInt("hotFailed", prefs.getInt(MAX, 0)).remove("hotTrial");
    }

    void restoreBundled() {
        if (!StartupSession.running)
            prefs.edit().remove(LIVE).remove(PREVIOUS).remove("hotTrial").remove("hotFailed")
                    .remove("stable").remove("safe").remove("failed").remove("failures").commit();
    }

    private static String identity(File file) throws Exception {
        android.system.StructStat st = android.system.Os.stat(file.getPath());
        return st.st_dev + "-" + st.st_ino;
    }

    // The renderer uses a private source plus a separate cache. Publish the
    // source first so that the verified cache is never older than its source.
    // Track ownership across restarts. Never replace a user's manual source.
    private void stageDriver(File target, File source, NativeBundle bundle, String key) throws Exception {
        String owned = prefs.getString(key, "");
        if (source == null && owned.isEmpty()) return;
        File parent = target.getParentFile();
        if (Files.isSymbolicLink(parent.toPath()) || Files.isSymbolicLink(target.toPath()))
            throw new IOException("Unexpected driver link");
        if (target.exists()) {
            if (!Files.isRegularFile(target.toPath(), LinkOption.NOFOLLOW_LINKS))
                throw new IOException("Invalid driver path");
            boolean ours = !owned.isEmpty() && owned.equals(identity(target));
            if (ours && source != null) {
                try {
                    bundle.verifyFile(parent, NativeBundle.DRIVER);
                    if (!key.equals("hotCache") || target.lastModified() >=
                            new File(filesDir,"custom_driver/" + NativeBundle.DRIVER).lastModified()) return;
                } catch (Exception stale) { /* Replace only the managed copy. */ }
            }
            if (ours) Files.delete(target.toPath());
            else if (source != null && key.equals("hotSource")) throw new IOException("Manual Turnip driver present");
        }
        if (source == null) {
            prefs.edit().remove(key).commit();
            return;
        }
        Files.createDirectories(parent.toPath());
        File tmp = File.createTempFile("turnip-", ".tmp", parent);
        try {
            try (FileInputStream in = new FileInputStream(source);
                 FileOutputStream out = new FileOutputStream(tmp)) {
                if (!tmp.setReadOnly()) throw new IOException("Read-only");
                ReleaseFeed.verify(in, out, bundle.lengths.get(NativeBundle.DRIVER),
                        bundle.digests.get(NativeBundle.DRIVER), n -> {});
                out.getFD().sync();
            }
            if (!prefs.edit().putString(key, identity(tmp)).commit() || !tmp.renameTo(target))
                throw new IOException("Cannot stage Turnip");
            bundle.verifyFile(parent, NativeBundle.DRIVER);
        } finally { tmp.delete(); }
    }

    void selectDriver(File source) throws Exception {
        NativeBundle bundle = source == null ? null : read(LIVE).bundle;
        stageDriver(new File(filesDir, "custom_driver/" + NativeBundle.DRIVER), source, bundle, "hotSource");
        stageDriver(new File(cacheDir, "custom_turnip/" + NativeBundle.DRIVER), source, bundle, "hotCache");
    }

    File resolve(boolean compat, boolean turnip) throws Exception {
        ReleaseFeed feed = read(LIVE);
        if (feed == null) {
            selectDriver(null);
            if (!prefs.getString(LIVE, "").isEmpty()) restoreInvalid();
            return null;
        }
        File dir = slot(feed.bundle.revision);
        try {
            String name = compat ? NativeBundle.COMPAT : NativeBundle.MAIN;
            for (String module : NativeBundle.NAMES) feed.bundle.verifyFile(dir,module);
            selectDriver(turnip ? new File(dir, NativeBundle.DRIVER) : null);
            return new File(dir, name);
        } catch (Exception invalid) {
            restoreInvalid();
            selectDriver(null);
            throw invalid;
        }
    }

    void restoreInvalid() {
        SharedPreferences.Editor edit = prefs.edit();
        if (prefs.getBoolean("hotTrial", false)) rollback(prefs, edit);
        else edit.remove(LIVE).remove(PREVIOUS).putInt("hotFailed", prefs.getInt(MAX, 0));
        edit.commit();
    }
}
