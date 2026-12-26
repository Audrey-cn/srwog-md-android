package dev.wie.ps4recomp;

import java.io.*;
import java.net.URL;
import java.nio.file.Files;
import java.security.SignatureException;
import javax.net.ssl.HttpsURLConnection;

/** A partial transfer is never a trusted update. Trust only the final signed length and digest. */
final class UpdateTransfer {
    static String mirror(String value) throws IOException {
        if (value.isEmpty()) return value;
        URL u = new URL(value);
        if (!"https".equals(u.getProtocol()) || u.getHost().isEmpty() || u.getUserInfo() != null)
            throw new IOException("Invalid mirror");
        return value;
    }

    interface Source { HttpsURLConnection open(String url, long offset) throws Exception; }

    static synchronized File download(File cache, String primary, String mirror, long size, String hash,
                                      ReleaseFeed.Progress progress, Source source) throws Exception {
        File part = new File(cache, "update-" + hash + ".part");
        if (Files.isSymbolicLink(part.toPath())) throw new IOException();
        File[] stale = cache.listFiles((dir, name) -> name.matches("update-[0-9a-f]{64}\\.part"));
        if (stale != null) for (File old : stale)
            if (old.lastModified() < System.currentTimeMillis() - 7L*86400000) old.delete();
        IOException failure = null;
        for (String url : new String[]{primary, mirror}) {
            if (url.isEmpty()) continue;
            long offset = part.length();
            if (offset >= size) { Files.delete(part.toPath()); offset = 0; }
            HttpsURLConnection c = null;
            try {
                progress.set((int)(100 * offset / size));
                c = source.open(url, offset);
                int status = c.getResponseCode();
                if (status == 200) offset = 0;
                else if (status != 206 || !("bytes " + offset + "-" + (size-1) + "/" + size)
                        .equals(c.getHeaderField("Content-Range"))) throw new IOException("Unexpected range");
                long total = offset;
                int previous = -1;
                try (InputStream in = c.getInputStream(); FileOutputStream out = new FileOutputStream(part, offset != 0)) {
                    byte[] buf = new byte[65536];
                    for (int n; (n=in.read(buf)) != -1;) {
                        if (Thread.currentThread().isInterrupted()) throw new InterruptedIOException();
                        total += n;
                        if (total > size) throw new IOException("Unexpected update length");
                        out.write(buf,0,n);
                        int percent = (int)(total*100/size);
                        if (previous != percent) progress.set(previous = percent);
                    }
                    out.getFD().sync();
                }
                if (total != size) throw new EOFException();
                try (InputStream in = new FileInputStream(part)) {
                    ReleaseFeed.verify(in, null, size, hash, n -> {});
                }
                File verified = File.createTempFile("verified-", ".tmp", cache);
                if (!part.renameTo(verified)) { verified.delete(); throw new IOException(); }
                return verified;
            } catch (SignatureException bad) {
                part.delete();
                failure = new IOException("Bad update digest",bad);
            } catch (IOException bad) {
                failure = bad;
            } finally { if (c != null) c.disconnect(); }
        }
        throw failure != null ? failure : new IOException("Missing update URL");
    }
}
