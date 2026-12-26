package dev.wie.ps4recomp;

import java.io.*;
import java.nio.file.*;
import java.util.*;
import java.util.zip.*;
import org.json.JSONObject;

/** Run on the host with a signed manifest and its offline snapshot. */
public final class NativeBundleTest {
    private static void check(boolean passed) {
        if (!passed) throw new AssertionError();
    }

    private static void rejectArchive(NativeBundle bundle, String name, byte[] bytes) throws Exception {
        File dir = Files.createTempDirectory("bundle-reject").toFile();
        Path path = Files.createTempFile("native-test", ".zip");
        try {
            try (ZipOutputStream zip = new ZipOutputStream(Files.newOutputStream(path))) {
                zip.putNextEntry(new ZipEntry(name));
                zip.write(bytes);
                zip.closeEntry();
            }
            UpdateTest.reject(() -> bundle.unpack(path.toFile(), dir));
        } finally {
            NativeUpdates.discard(dir);
            Files.delete(path);
        }
    }

    public static void main(String[] args) throws Exception {
        String raw = Files.readString(Path.of(args[0]));
        ReleaseFeed feed = new ReleaseFeed(raw, "dev.wie.ps4recomp.turnip");
        NativeBundle bundle = feed.bundle;
        check(bundle != null && feed.applies(feed.code));
        JSONObject data = new JSONObject(new String(Base64.getDecoder().decode(
                new JSONObject(raw).getString("payload")), java.nio.charset.StandardCharsets.UTF_8));
        JSONObject modules = data.getJSONObject("native");
        UpdateTest.reject(() -> new NativeBundle(modules, feed.code+1));
        UpdateTest.reject(() -> new NativeBundle(modules.put("abi", "x86"), feed.code));
        modules.put("abi","arm64-v8a");
        UpdateTest.reject(() -> new NativeBundle(modules.put("url","http://example.invalid"),feed.code));
        File file = new File(args[1]);
        byte[] bytes = Files.readAllBytes(file.toPath());
        ReleaseFeed.verify(new ByteArrayInputStream(bytes),null,bundle.size,bundle.hash,n -> {});
        bytes[bytes.length/2] ^= 1;
        UpdateTest.reject(() -> ReleaseFeed.verify(new ByteArrayInputStream(bytes),null,bundle.size,bundle.hash,n -> {}));
        UpdateTest.reject(() -> ReleaseFeed.verify(new ByteArrayInputStream(bytes,0,bytes.length-1),null,
                bundle.size,bundle.hash,n -> {}));
        File dir = Files.createTempDirectory("bundle-test").toFile();
        try {
            bundle.unpack(file,dir);
            for (String name : NativeBundle.NAMES) bundle.verifyFile(dir,name);
            File driver = new File(dir,NativeBundle.DRIVER);
            byte[] body = Files.readAllBytes(driver.toPath());
            rejectArchive(bundle, NativeBundle.DRIVER, body);
            rejectArchive(bundle, "unknown.so",body);
            body[body.length-1] ^= 1;
            check(driver.delete());
            Files.write(driver.toPath(),body);
            check(driver.setReadOnly());
            UpdateTest.reject(() -> bundle.verifyFile(dir,NativeBundle.DRIVER));
            rejectArchive(bundle,NativeBundle.DRIVER,body);
        } finally { NativeUpdates.discard(dir); }
        System.out.println("PASS: signed snapshot, exact ABI, wrong code, corruption, truncation, file list and revalidation");
    }
}
