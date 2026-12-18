package dev.wie.ps4recomp;

import android.content.Context;
import android.content.SharedPreferences;
import android.os.Build;
import java.io.IOException;

final class UpdateStore {
    final SharedPreferences prefs;
    final String app;
    final int code;
    final String version;

    UpdateStore(Context context) {
        prefs = context.getSharedPreferences("graphics_boot", Context.MODE_PRIVATE);
        app = context.getPackageName();
        try {
            android.content.pm.PackageInfo info = context.getPackageManager().getPackageInfo(app, 0);
            code = info.versionCode;
            version = info.versionName;
        } catch (Exception e) { throw new IllegalStateException(e); }
    }

    ReleaseFeed get(String key) {
        String raw = prefs.getString(key, "");
        if (!raw.isEmpty()) try { return new ReleaseFeed(raw, app); } catch (Exception ignored) {}
        return null;
    }

    ReleaseFeed active() {
        ReleaseFeed feed = get("live");
        return feed != null && feed.applies(code) ? feed : null;
    }

    // Keep the previous proven config until the new one presents stable frames.
    void prepare() {
        ReleaseFeed delayed = get("delayed");
        if (delayed != null) {
            prefs.edit().remove("delayed").apply();
            try { accept(delayed); } catch (Exception ignored) {}
        }
        if (prefs.getInt("runtimeCode", 0) != code) {
            prefs.edit().putInt("runtimeCode", code).remove("failures").remove("failed")
                    .remove("stable").remove("safe").remove("lastAttempt").commit();
        }
        ReleaseFeed last = get("latest");
        if (last != null && last.applies(code) && last.revision > prefs.getInt("applied", 0))
            apply(last);
    }

    private void apply(ReleaseFeed feed) {
        SharedPreferences.Editor edit = prefs.edit();
        if (!prefs.getBoolean("trial", false)) edit.putString("previous", prefs.getString("live", ""));
        edit.putString("live", feed.raw).putInt("applied", feed.revision)
                .putBoolean("trial", true).remove("rolledBack").commit();
    }

    void accept(ReleaseFeed feed) throws Exception {
        ReleaseFeed last = get("latest");
        if (last != null && (feed.revision < last.revision || feed.code < last.code ||
                (last.revision == feed.revision && !last.raw.equals(feed.raw)))) throw new IOException();
        if (!prefs.edit().putString("latest", feed.raw).commit())
            throw new IOException();
        if (feed.applies(code) && feed.revision > prefs.getInt("applied", 0)) apply(feed);
    }

    static void rollback(SharedPreferences prefs, SharedPreferences.Editor edit) {
        if (!prefs.getBoolean("trial", false)) return;
        edit.putString("live", prefs.getString("previous", "")).remove("previous")
                .remove("trial").putInt("rolledBack", prefs.getInt("applied", 0));
    }

    StartupPolicy.Plan automatic(StartupPolicy gpu, StartupPolicy.Plan original) {
        ReleaseFeed f = active();
        if (f == null || original == null || prefs.getInt("failures", 0) > 0) return original;
        boolean system = gpu.system && ReleaseFeed.matches(f.system, Build.MODEL);
        return new StartupPolicy.Plan(system ? StartupPolicy.SYSTEM : original.driver,
                original.safe || ReleaseFeed.matches(f.compatible, Build.MODEL));
    }
}
