package dev.wie.ps4recomp;

import org.json.JSONObject;
import java.io.*;
import java.net.*;
import java.nio.charset.StandardCharsets;
import java.security.*;
import java.security.spec.X509EncodedKeySpec;
import java.util.Base64;
import javax.net.ssl.HttpsURLConnection;

/** Signed settings, version-bound native snapshots and OS-installed launcher upgrades. */
final class ReleaseFeed {
    static final String CHANNEL = BuildConfig.SRW_UPDATE_URL;
    private static final String KEY = BuildConfig.SRW_UPDATE_PUBLIC_KEY;
    static boolean enabled() { return !CHANNEL.isEmpty() && !KEY.isEmpty(); }
    static final int LIMIT = 32768;
    final String raw, name, notes, url, mirror, hash, compatible, system;
    final int code, revision, min, max, radius, gap;
    final long size;
    final NativeBundle bundle;

    static int value(JSONObject obj, String field, int min, int max) throws Exception {
        long n = obj.getLong(field);
        if (n < min || n > max) throw new IOException(field);
        return (int)n;
    }

    ReleaseFeed(String envelope, String app) throws Exception {
        if (!enabled()) throw new IOException("No trusted update channel");
        raw = envelope;
        if (raw.length() > LIMIT) throw new IOException();
        JSONObject outer = new JSONObject(raw);
        byte[] data = Base64.getDecoder().decode(outer.getString("payload"));
        Signature verifier = Signature.getInstance("SHA256withRSA");
        verifier.initVerify(KeyFactory.getInstance("RSA").generatePublic(
                new X509EncodedKeySpec(Base64.getDecoder().decode(KEY))));
        verifier.update(data);
        if (!verifier.verify(Base64.getDecoder().decode(outer.getString("signature"))))
            throw new SignatureException();
        JSONObject json = new JSONObject(new String(data, StandardCharsets.UTF_8));
        if (!CHANNEL.equals(json.getString("channel")) || json.getInt("schema") != 1 || !json.getString("package").equals(app)) throw new IOException();
        revision = value(json, "revision", 1, Integer.MAX_VALUE);
        min = value(json, "minCode", 1, Integer.MAX_VALUE);
        max = value(json, "maxCode", min, Integer.MAX_VALUE);
        code = value(json, "code", 1, Integer.MAX_VALUE);
        name = json.getString("version");
        notes = json.getString("notes");
        size = value(json, "bytes", 1, 256 * 1024 * 1024);
        hash = json.getString("sha256");
        url = json.getString("url");
        mirror = UpdateTransfer.mirror(json.optString("mirror", ""));
        if (!hash.matches("[0-9a-f]{64}") || (!url.isEmpty() && (!url.startsWith("https://") ||
                new URL(url).getHost().isEmpty())) || name.length() > 50 || notes.length() > 800)
            throw new IOException();
        JSONObject config = json.getJSONObject("config");
        radius = value(config, "tapRadiusDp", 16, 60);
        gap = value(config, "tapGapMs", 160, 450);
        compatible = config.getString("safeModels");
        system = config.getString("systemModels");
        bundle = json.has("native") ? new NativeBundle(json.getJSONObject("native"), code) : null;
    }

    boolean applies(int installed) { return installed >= min && installed <= max; }

    static boolean matches(String models, String model) {
        for (String s : models.split(",")) if (!s.trim().isEmpty() && model.equalsIgnoreCase(s.trim())) return true;
        return false;
    }

    static HttpsURLConnection open(String url, int timeout) throws Exception {
        return open(url, timeout, 0);
    }

    static HttpsURLConnection open(String url, int timeout, long offset) throws Exception {
        URL target = new URL(url);
        for (int i = 0; i < 6; i++) {
            if (!"https".equals(target.getProtocol()) || target.getUserInfo() != null) throw new IOException();
            HttpsURLConnection c = (HttpsURLConnection)target.openConnection();
            c.setConnectTimeout(timeout);
            c.setReadTimeout(timeout);
            c.setInstanceFollowRedirects(false);
            c.setUseCaches(false);
            c.setRequestProperty("Accept-Encoding", "identity");
            if (offset > 0) c.setRequestProperty("Range", "bytes=" + offset + "-");
            try {
                int status = c.getResponseCode();
                if (status == 200 || (status == 206 && offset > 0)) return c;
                if (status == 416 && offset > 0) {
                    c.disconnect();
                    offset = 0;
                    target = new URL(url);
                    continue;
                }
                String location = c.getHeaderField("Location");
                if (status == 404) throw new FileNotFoundException();
                if (status < 300 || status > 399 || location == null) throw new IOException();
                target = new URL(target, location);
            } catch (Exception ex) { c.disconnect(); throw ex; }
            c.disconnect();
        }
        throw new IOException();
    }

    static String read(InputStream in) throws IOException {
        ByteArrayOutputStream out = new ByteArrayOutputStream();
        byte[] buffer = new byte[4096];
        for (int n; (n = in.read(buffer)) != -1;) {
            if (out.size() + n > LIMIT || Thread.currentThread().isInterrupted()) throw new IOException();
            if (out != null) out.write(buffer, 0, n);
        }
        return out.toString("UTF-8");
    }

    static String fetch() throws Exception {
        if (!enabled()) throw new IOException("No trusted update channel");
        HttpsURLConnection c = open(CHANNEL, 6000);
        try (InputStream in = c.getInputStream()) { return read(in); }
        finally { c.disconnect(); }
    }

    interface Progress { void set(int percent); }

    void copyVerified(InputStream in, OutputStream out, Progress progress) throws Exception {
        verify(in, out, size, hash, progress);
    }

    static void verify(InputStream in, OutputStream out, long size, String hash, Progress progress) throws Exception {
        MessageDigest digest = MessageDigest.getInstance("SHA-256");
        long total = 0;
        int percent = -1;
        byte[] buffer = new byte[65536];
        for (int n; (n = in.read(buffer)) != -1;) {
            total += n;
            if (total > size || Thread.currentThread().isInterrupted()) throw new IOException();
            digest.update(buffer, 0, n);
            if (out != null) out.write(buffer, 0, n);
            int p = (int)(total * 100 / size);
            if (p != percent) progress.set(percent = p);
        }
        if (total != size || !String.format(java.util.Locale.ROOT, "%064x",
                new java.math.BigInteger(1, digest.digest())).equals(hash)) throw new SignatureException();
    }
}
