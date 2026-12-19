package dev.wie.ps4recomp;

import org.json.JSONObject;
import java.io.*;
import java.net.URL;
import java.nio.file.*;
import java.util.*;
import java.util.zip.*;

/** One complete, signed ARM64 snapshot. Archive paths are never used as output paths. */
final class NativeBundle {
    static final String MAIN = "libmain.so", COMPAT = "libmain_compat.so", DRIVER = "libvulkan_freedreno.so";
    static final List<String> NAMES = Arrays.asList(MAIN, COMPAT, DRIVER);
    final int revision, size;
    final boolean frameLimit;
    final String url, mirror, hash;
    final Map<String, Integer> lengths = new HashMap<>();
    final Map<String, String> digests = new HashMap<>();

    private static String digest(JSONObject obj) throws Exception {
        String hash = obj.getString("sha256");
        if (!hash.matches("[0-9a-f]{64}")) throw new IOException("SHA-256");
        return hash;
    }

    NativeBundle(JSONObject data, int code) throws Exception {
        if (data.getInt("baseCode") != code || !"arm64-v8a".equals(data.getString("abi")))
            throw new IOException("Native ABI");
        frameLimit = Boolean.TRUE.equals(data.opt("frameLimitV1"));
        revision = ReleaseFeed.value(data, "revision", 1, Integer.MAX_VALUE);
        size = ReleaseFeed.value(data, "bytes", 1, 256 << 20);
        hash = digest(data);
        url = data.getString("url");
        mirror = UpdateTransfer.mirror(data.optString("mirror", ""));
        if (!url.isEmpty()) {
            URL address = new URL(url);
            if (!"https".equals(address.getProtocol()) || address.getHost().isEmpty()
                    || address.getUserInfo() != null) throw new IOException("HTTPS");
        }
        JSONObject files = data.getJSONObject("files");
        if (files.length() != NAMES.size()) throw new IOException("Unexpected native file list");
        for (String name : NAMES) {
            JSONObject file = files.getJSONObject(name);
            lengths.put(name, ReleaseFeed.value(file, "bytes", 65536, 128 << 20));
            digests.put(name, digest(file));
        }
    }

    static void checkElf(File file) throws IOException {
        byte[] h = new byte[20];
        try (DataInputStream input = new DataInputStream(new FileInputStream(file))) {
            input.readFully(h);
        }
        if (h[0]!=127 || h[1]!='E' || h[2]!='L' || h[3]!='F' || h[4]!=2 || h[5]!=1 ||
                h[16]!=3 || h[17]!=0 || (h[18]&255)!=183 || h[19]!=0)
            throw new IOException("Expected ARM64 shared library");
    }

    void verifyFile(File dir, String name) throws Exception {
        File file = new File(dir, name);
        // Android may alias /data/user/0 to /data/data. Check each component
        // below the app-owned root, leaving the platform alias intact.
        if (!NAMES.contains(name) || Files.isSymbolicLink(dir.getParentFile().toPath()) ||
                Files.isSymbolicLink(dir.toPath()) || !Files.isRegularFile(file.toPath(), LinkOption.NOFOLLOW_LINKS)
                || file.length() != lengths.get(name) || file.canWrite()) throw new IOException("Unsafe library");
        try (InputStream in = new FileInputStream(file)) {
            ReleaseFeed.verify(in, null, lengths.get(name), digests.get(name), n -> {});
        }
        checkElf(file);
    }

    void unpack(File archive, File dir) throws Exception {
        Set<String> missing = new HashSet<>(NAMES);
        try (ZipInputStream zip = new ZipInputStream(new BufferedInputStream(new FileInputStream(archive)))) {
            for (ZipEntry entry; (entry=zip.getNextEntry()) != null;) {
                String name = entry.getName();
                if (!missing.remove(name) || entry.isDirectory()) throw new IOException("Unexpected ZIP entry");
                File file = new File(dir, name);
                if (!file.createNewFile()) throw new IOException("Duplicate");
                try (FileOutputStream out = new FileOutputStream(file)) {
                    // Make the new private file read-only before writing through its open descriptor.
                    if (!file.setReadOnly()) throw new IOException("Read-only");
                    ReleaseFeed.verify(zip, out, lengths.get(name), digests.get(name), n -> {});
                    out.getFD().sync();
                }
                checkElf(file);
            }
        }
        if (!missing.isEmpty()) throw new IOException("Incomplete native update");
    }
}
