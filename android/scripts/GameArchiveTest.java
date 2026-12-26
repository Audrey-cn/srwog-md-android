package dev.wie.ps4recomp;

import java.io.*;
import java.nio.file.*;
import java.security.MessageDigest;
import java.util.*;
import java.util.zip.*;

public final class GameArchiveTest {
    static void require(boolean condition) { if (!condition) throw new AssertionError(); }

    static String hash(byte[] source) throws Exception {
        StringBuilder result = new StringBuilder();
        for (byte b : MessageDigest.getInstance("SHA-256").digest(source))
            result.append(String.format(Locale.ROOT, "%02x", b & 255));
        return result.toString();
    }

    static byte[] archive(String extra) throws Exception {
        ByteArrayOutputStream output = new ByteArrayOutputStream();
        try (ZipOutputStream zip = new ZipOutputStream(output)) {
            for (String name : new String[]{"guest_image.bin", "app0/archive/common.zpsarc",
                    "app0/movie/mv_archive.slim.cpk", "app0/archive/battle.zpsarc", "app0/sce_sys/param.sfo", extra}) {
                byte[] data = name.endsWith("param.sfo") ? SaveReviewTest.metadata(null) : new byte[]{1,2,3,4};
                ZipEntry entry = new ZipEntry(name);
                CRC32 crc = new CRC32();
                crc.update(data);
                entry.setCrc(crc.getValue());
                entry.setSize(data.length);
                entry.setMethod(ZipEntry.STORED);
                zip.putNextEntry(entry);
                zip.write(data);
                zip.closeEntry();
            }
        }
        return output.toByteArray();
    }

    static void install(File root, byte[] data, String digest) throws Exception {
        GameArchive.install(new ByteArrayInputStream(data), root, digest, data.length, n -> {});
    }

    public static void main(String[] args) throws Exception {
        if (args.length == 3) {
            try (InputStream source = new FileInputStream(args[0])) {
                GameArchive.install(source, new File(args[1]), args[2], new File(args[0]).length(), n -> {});
                require(GameArchive.ready(new File(args[1])));
            }
            return;
        }
        Path tmp = Files.createTempDirectory("srw-import").toRealPath();
        File root = tmp.toFile();
        Path save = Files.createDirectories(tmp.resolve("saves")).resolve("map.sav");
        Files.write(save, new byte[]{9});
        byte[] valid = archive("app0/overlay/@Zh/tree.png");
        String sha = hash(valid);
        try {
            for (byte[] bad : new byte[][] {archive("app0/../saves/map.sav"),
                    archive("saves/map.sav"), Arrays.copyOf(valid, valid.length - 1),
                    archive("app0/other.file")}) {
                try { install(root, bad, sha); throw new AssertionError(); }
                catch (IOException expected) { require(!GameArchive.ready(root)); }
                require(!tmp.resolve(".srw-import-1").toFile().exists());
            }
            install(root, valid, sha);
            require(GameArchive.ready(root));
            try { install(root, valid, sha); throw new AssertionError(); }
            catch (GameArchive.ExistingData expected) {}
            require(Arrays.equals(Files.readAllBytes(save), new byte[]{9}));
            Path stage = Files.createDirectories(tmp.resolve(".srw-import-1"));
            Files.createFile(stage.resolve(".verified"));
            Files.move(tmp.resolve("app0"), stage.resolve("app0"));
            GameArchive.recover(root);
            require(GameArchive.ready(root));
            Path title = tmp.resolve("app0/sce_sys/param.sfo");
            Files.write(title, new byte[512]);
            require(!GameArchive.ready(root));
            Files.delete(title);
            require(!GameArchive.ready(root));
        } finally {
            try (java.util.stream.Stream<Path> paths = Files.walk(tmp)) {
                for (Path path : paths.sorted(Comparator.reverseOrder()).toArray(Path[]::new)) Files.delete(path);
            }
        }
    }
}
