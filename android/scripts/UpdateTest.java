package dev.wie.ps4recomp;

import java.io.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.util.Base64;
import org.json.JSONObject;

/** Host tests: pass a local signed manifest and its corresponding APK. */
public final class UpdateTest {
    private static void check(boolean yes) {
        if (!yes) throw new AssertionError();
    }
    interface Attempt { void run() throws Exception; }
    static void reject(Attempt attempt) {
        try { attempt.run(); throw new AssertionError("Unexpected acceptance"); }
        catch (Exception expected) {}
    }
    public static void main(String[] args) throws Exception {
        String app = "dev.wie.ps4recomp.turnip";
        String raw = Files.readString(Path.of(args[0]));
        ReleaseFeed f = new ReleaseFeed(raw, app);
        check(f.applies(f.min) && !f.applies(f.min - 1) && !f.applies(f.max + 1));
        check(ReleaseFeed.matches("XY, V2157A","v2157a") && !ReleaseFeed.matches("V2157","V2157A"));
        reject(() -> new ReleaseFeed(raw, app+".test"));
        JSONObject json = new JSONObject(raw);
        byte[] data = Base64.getDecoder().decode(json.getString("payload"));
        data[12] ^= 1;
        json.put("payload", Base64.getEncoder().encodeToString(data));
        reject(() -> new ReleaseFeed(json.toString(), app));
        reject(() -> ReleaseFeed.read(new ByteArrayInputStream(new byte[ReleaseFeed.LIMIT+1])));
        reject(() -> ReleaseFeed.open("http://localhost/", 1));
        byte[] apk = Files.readAllBytes(Path.of(args[1]));
        int[] progress = {-1};
        f.copyVerified(new ByteArrayInputStream(apk), OutputStream.nullOutputStream(),
                n -> { check(n > progress[0]); progress[0] = n; });
        check(progress[0] == 100);
        apk[apk.length-1] ^= 1;
        reject(() -> f.copyVerified(new ByteArrayInputStream(apk), OutputStream.nullOutputStream(), n -> {}));
        reject(() -> f.copyVerified(new ByteArrayInputStream(apk, 0, apk.length-1), OutputStream.nullOutputStream(), n -> {}));
        // A synthetic native tombstone with a relative PC, absolute PC and a private module path.
        byte[] path = "/private/path/libmain.so".getBytes(StandardCharsets.UTF_8);
        ByteArrayOutputStream trace = new ByteArrayOutputStream();
        trace.write(new byte[]{48,7,(byte)130,1,(byte)(path.length+12),8,7,18,
                (byte)(path.length+8),34,(byte)(path.length+6),8,33,16,99,50,(byte)path.length});
        trace.write(path);
        check(CrashFrames.extract(new ByteArrayInputStream(trace.toByteArray())).equals("\nlibmain.so +0x21"));
        check(CrashFrames.extract(new ByteArrayInputStream(new byte[]{(byte)130,1,99})).isEmpty());
        System.out.println("Update integrity and crash-frame checks passed");
    }
}
