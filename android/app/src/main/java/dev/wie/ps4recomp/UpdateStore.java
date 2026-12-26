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

    UpdateStore(SharedPreferences prefs, String app, int code, String version) {
        this.prefs = prefs;
        this.app = app;
        this.code = code;
        this.version = version;
    }

    ReleaseFeed get(String key) {
        String raw = prefs.getString(key, "");
        if (!raw.isEmpty()) try {
            ReleaseFeed feed = new ReleaseFeed(raw, app);
            if (feed.code > code || (feed.code == code && version.equals(feed.name))) return feed;
        } catch (Exception ignored) {}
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
        // A newly signed, matching recovery policy may unlock one attempt.
        // Never clear failures for an unrelated touch-only update or a replay.
        if (prefs.getInt("failures", 0) > 0 && !prefs.getBoolean("pending", false)) {
            String record = prefs.getString("probe", "");
            try {
                StartupPolicy gpu = new StartupPolicy(record, true);
                if (recoveryChange(gpu, active(), feed, Build.MODEL))
                    edit.remove("failures").remove("failed").remove("stable").remove("safe");
            } catch (IllegalArgumentException ignored) {}
        }
        edit.putString("live", feed.raw).putInt("applied", feed.revision)
                .putBoolean("trial", true).remove("rolledBack").commit();
    }

    static boolean recoveryChange(StartupPolicy gpu, ReleaseFeed previous, ReleaseFeed feed, String model) {
        return gpu.canRetryPolicy(previous != null && ReleaseFeed.matches(previous.compatible, model),
                previous != null && ReleaseFeed.matches(previous.system, model),
                ReleaseFeed.matches(feed.compatible, model), ReleaseFeed.matches(feed.system, model));
    }

    void accept(ReleaseFeed feed) throws Exception {
        if (feed.code < code || (feed.code == code && (!feed.applies(code) || !version.equals(feed.name))))
            throw new IOException("Wrong launcher version");
        ReleaseFeed last = get("latest");
        if (last != null && (feed.revision < last.revision || feed.code < last.code ||
                (last.revision == feed.revision && !last.raw.equals(feed.raw)))) throw new IOException();
        if (!prefs.edit().putString("latest", feed.raw).commit())
            throw new IOException();
        if (feed.applies(code) && feed.revision > prefs.getInt("applied", 0)) apply(feed);
    }

    static void rollback(SharedPreferences prefs, SharedPreferences.Editor edit) {
        NativeUpdates.rollback(prefs, edit);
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
