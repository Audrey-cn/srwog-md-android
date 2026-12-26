package dev.wie.ps4recomp;

import android.content.Context;
import java.io.File;
import java.nio.file.Files;

/** SDL requires a filesystem path with seekable files. Keep saves on the original volume. */
final class GameLocation {
    static boolean media(Context context) {
        return context.getSharedPreferences("graphics_boot", Context.MODE_PRIVATE).getBoolean("mediaRoot", false);
    }

    static File current(Context context) {
        return media(context) ? shared(context) : context.getExternalFilesDir(null);
    }

    @SuppressWarnings("deprecation")
    static File shared(Context context) {
        File[] roots = context.getExternalMediaDirs();
        if (roots.length == 0 || roots[0] == null) return null;
        File data = new File(roots[0], "MoonDwellers");
        if (Files.isSymbolicLink(data.toPath()) || (!data.isDirectory() && !data.mkdirs())) return null;
        return data;
    }
}
