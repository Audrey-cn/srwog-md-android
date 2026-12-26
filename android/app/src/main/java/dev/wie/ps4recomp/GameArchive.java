package dev.wie.ps4recomp;

import java.io.*;
import java.nio.file.Files;
import java.security.DigestInputStream;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.HashSet;
import java.util.Locale;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;

/** Accept only the exact local data archive paired with this build. */
final class GameArchive {
    interface Progress { void bytes(long done); }
    static final class BadData extends IOException {}
    static final class NoSpace extends IOException {}
    static final class ExistingData extends IOException {}
    private static final String STAGE = ".srw-import-1";
    private static final String IMAGE = "guest_image.bin";
    private static final String[] ESSENTIAL = {IMAGE, "app0/archive/common.zpsarc",
            "app0/archive/battle.zpsarc", "app0/movie/mv_archive.slim.cpk"};
    private static final long RESERVE = 256L * 1024 * 1024;

    static boolean ready(File root) {
        if (root == null) return false;
        for (String name : ESSENTIAL) {
            File file = new File(root, name);
            if (!file.isFile() || file.length() == 0) return false;
        }
        try { SaveMetadata.check(new File(root, "app0/sce_sys/param.sfo"), null); }
        catch (IOException invalid) { return false; }
        return true;
    }

    private static void removeStage(File file) throws IOException {
        if (Files.isSymbolicLink(file.toPath())) throw new BadData();
        if (!file.exists()) return;
        if (file.isDirectory()) {
            File[] children = file.listFiles();
            if (children == null) throw new IOException();
            for (File child : children) removeStage(child);
        }
        if (!file.delete()) throw new IOException();
    }

    private static void move(File from, File to) throws IOException {
        if (to.exists() || !from.renameTo(to)) throw new IOException();
    }

    // A killed process can leave a verified guest image waiting for the second rename.
    static synchronized void recover(File root) throws IOException {
        File stage = new File(root, STAGE);
        if (Files.isSymbolicLink(stage.toPath())) throw new BadData();
        if (new File(stage, ".verified").isFile() && !new File(stage, IMAGE).exists()
                && new File(root, IMAGE).isFile() && !new File(root, "app0").exists())
            move(new File(stage, "app0"), new File(root, "app0"));
        removeStage(stage);
    }

    static synchronized void install(InputStream source, File root, String expected,
                                     long length, Progress progress) throws IOException {
        recover(root);
        File image = new File(root, IMAGE), data = new File(root, "app0");
        if (image.exists() || data.exists()) throw new ExistingData();
        if (root.getUsableSpace() < length + RESERVE) throw new NoSpace();
        File stage = new File(root, STAGE);
        if (!stage.mkdir()) throw new IOException();
        try {
            extract(source, stage, expected, length, progress);
            if (!ready(stage) || !new File(stage, ".verified").createNewFile()) throw new BadData();
            move(new File(stage, IMAGE), image);
            try {
                move(new File(stage, "app0"), data);
            } catch (IOException e) {
                move(image, new File(stage, IMAGE));
                throw e;
            }
        } finally {
            removeStage(stage);
        }
    }

    private static void extract(InputStream source, File stage, String expected, long length,
                                Progress progress) throws IOException {
        MessageDigest sha;
        try { sha = MessageDigest.getInstance("SHA-256"); }
        catch (NoSuchAlgorithmException e) { throw new IOException(e); }
        byte[] buf = new byte[256 * 1024];
        long done = 0, next = 0;
        HashSet<String> seen = new HashSet<>();
        try (DigestInputStream input = new DigestInputStream(new BufferedInputStream(source, buf.length), sha);
             ZipInputStream zip = new ZipInputStream(input)) {
            ZipEntry e;
            while ((e = zip.getNextEntry()) != null) {
                String name = e.getName();
                if (e.getMethod() != ZipEntry.STORED || e.isDirectory() || e.getSize() <= 0 ||
                        e.getSize() > length - done || name.length() > 240 ||
                        !(IMAGE.equals(name) || name.startsWith("app0/")) ||
                        name.contains("..") || name.contains("\\") || name.contains("//") ||
                        !seen.add(name) || seen.size() > 512) throw new BadData();
                File dest = new File(stage, name);
                if (!dest.getCanonicalPath().startsWith(stage.getCanonicalPath() + File.separator))
                    throw new BadData();
                File parent = dest.getParentFile();
                if (!parent.isDirectory() && !parent.mkdirs()) throw new IOException();
                try (FileOutputStream out = new FileOutputStream(dest)) {
                    int read;
                    while ((read = zip.read(buf)) != -1) {
                        if (Thread.currentThread().isInterrupted()) throw new InterruptedIOException();
                        done += read;
                        if (done > length) throw new BadData();
                        out.write(buf, 0, read);
                        if (done >= next) {
                            progress.bytes(done);
                            next = done + 16L * 1024 * 1024;
                        }
                    }
                    out.getFD().sync();
                }
            }
            // Include the central directory in the digest, even on non-seekable SAF streams.
            long tail = 0;
            int n;
            while ((n = input.read(buf)) != -1) if ((tail += n) > 1024 * 1024) throw new BadData();
        }
        StringBuilder actual = new StringBuilder();
        for (byte b : sha.digest()) actual.append(String.format(Locale.ROOT, "%02x", b & 255));
        if (!actual.toString().equals(expected)) throw new BadData();
    }
}
