package dev.wie.ps4recomp;

import java.io.*;
import java.nio.file.*;
import java.util.UUID;

/** A permission result and URI refer to exactly one immutable verified APK. */
final class InstallerArtifact {
    private static final String NAME = "install-[0-9a-f]{64}-[0-9a-f-]{36}\\.apk";
    final File file;
    final ReleaseFeed feed;

    InstallerArtifact(File cache, File verified, ReleaseFeed feed) throws IOException {
        this.feed = feed;
        if (!cache.equals(verified.getParentFile()) || Files.isSymbolicLink(verified.toPath())
                || verified.length()!=feed.size || !verified.setReadOnly()) throw new IOException();
        file = new File(cache, "install-" + feed.hash + "-" + UUID.randomUUID() + ".apk");
        Files.move(verified.toPath(), file.toPath());
    }

    static File resolve(File cache, String name) throws FileNotFoundException {
        if (name == null || !name.matches(NAME)) throw new FileNotFoundException();
        File file = new File(cache,name);
        if (!Files.isRegularFile(file.toPath(),LinkOption.NOFOLLOW_LINKS) || file.canWrite())
            throw new FileNotFoundException();
        return file;
    }

    void verify() throws Exception {
        try (FileInputStream in = new FileInputStream(resolve(file.getParentFile(),file.getName()))) {
            feed.copyVerified(in,null,n -> {});
        }
    }

    static void clean(File cache) {
        File[] files = cache.listFiles((dir,name) -> name.matches(NAME) || name.equals("launcher-update.apk"));
        if (files != null) for (File file : files)
            if (file.lastModified() < System.currentTimeMillis()-86400000L) file.delete();
    }
}
