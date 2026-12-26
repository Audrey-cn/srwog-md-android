package dev.wie.ps4recomp;

import java.io.*;
import java.net.URL;
import java.nio.file.*;
import java.security.MessageDigest;
import java.security.cert.Certificate;
import java.util.*;
import java.util.zip.*;
import javax.net.ssl.HttpsURLConnection;

public final class PlayerToolsTest {
    static void check(boolean condition) { if (!condition) throw new AssertionError(); }

    static void gesture() {
        TwoFinger t = new TwoFinger(2);
        t.begin(0,0,100,0,0,true);
        check(t.move(1,0,101,0,12) == 0 && t.end(92) == TwoFinger.BACK);
        t.begin(0,0,100,0,0,true);
        check(t.move(-20,0,120,0,8) == TwoFinger.IN);
        check(t.move(5,0,95,0,30) == 0);
        check(t.move(5,0,95,0,160) == TwoFinger.OUT && t.end(165) == 0);
        t.begin(0,0,0,100,0,true);
        check(t.move(0,0,0,50,8) == TwoFinger.OUT);
        t.begin(0,0,100,0,0,true);
        check(t.move(84,0,184,0,80) == TwoFinger.NEXT);
        check(t.move(84,0,300,0,120) == 0 && t.end(130) == 0);
        t.begin(0,0,100,0,0,false);
        check(t.end(200) == 0);
    }

    static void profile(File dir) throws Exception {
        Path config = dir.toPath().resolve("render_scale.txt");
        Files.writeString(config, "# keep\nvsync=1\n720\nscale=900\ncas=0.25\n");
        GraphicsProfile profile = new GraphicsProfile(dir);
        check(profile.selected[0] == 2 && profile.selected[2] == 2);
        profile.selected[0] = 3;
        profile.save();
        check(Files.readString(config).equals("# keep\nvsync=1\nscale=1080\ncas=0.25\n"));
        check(FrameStats.parse("fps=60") == null);
        String[] fps = FrameStats.parse("[PRESENT] flip=360 scene=1 mult=1 rate=-1 frames=120 fps=43.1 interval_p95_ms=31.21 avg_ms acquire=1.0 submit=3.0");
        check(fps[0].equals("43.1 FPS") && fps[1].contains("submit=3.0"));
    }

    static byte[] archive(String slot, byte value) throws Exception {
        ByteArrayOutputStream out = new ByteArrayOutputStream();
        try (ZipOutputStream zip = new ZipOutputStream(out)) {
            for (String name : new String[]{"PARMDAT.SAV","SYSDATA.SAV","SYSFLAG.SAV","sce_sys/param.bin"}) {
                zip.putNextEntry(new ZipEntry(slot + "/" + name));
                zip.write(name.startsWith("sce") ? new byte[1328] : new byte[]{value});
            }
        }
        return out.toByteArray();
    }

    static void saves(File dir) throws Exception {
        SaveArchive a = new SaveArchive(dir);
        String slot = "SAVEDATA-OMI-SCN26121623285210";
        byte[] good = archive(slot,(byte)1);
        for (byte[] bad : new byte[][]{archive("../bad",(byte)0),archive("Other",(byte)0),
                                      Arrays.copyOf(good,good.length-9)}) {
            try { a.preview(new ByteArrayInputStream(bad)); throw new AssertionError(); }
            catch (IOException expected) { check(!a.current.exists()); }
        }
        check(a.preview(new ByteArrayInputStream(good)) == 1 && a.conflicts == 0);
        a.commit(false,false);
        a.discard();
        Path file = a.current.toPath().resolve(slot+"/PARMDAT.SAV");
        check(a.preview(new ByteArrayInputStream(archive(slot,(byte)2))) == 1 && a.conflicts == 1);
        a.commit(false,true);
        a.discard();
        check(Files.readAllBytes(file)[0] == 2);
        a.commit(true,true);
        a.discard();
        check(Files.readAllBytes(file)[0] == 1);
        File swap = new File(dir,".moon-swapping");
        check(a.current.renameTo(swap));
        SaveArchive.recover(dir);
        check(Files.readAllBytes(file)[0] == 1 && a.backup.isDirectory());
        check(a.current.renameTo(swap) && a.backup.renameTo(a.current));
        SaveArchive.recover(dir);
        check(Files.readAllBytes(file)[0] == 2 && a.backup.isDirectory());
    }

    static HttpsURLConnection response(byte[] data, int offset, boolean partial) throws Exception {
        return new HttpsURLConnection(new URL("https://example.invalid/")) {
            public int getResponseCode() { return partial ? 206 : 200; }
            public String getHeaderField(String key) { return "bytes "+offset+"-"+(data.length-1)+"/"+data.length; }
            public InputStream getInputStream() { return new ByteArrayInputStream(data, offset, data.length-offset); }
            public String getCipherSuite() { throw new UnsupportedOperationException(); }
            public Certificate[] getLocalCertificates() { throw new UnsupportedOperationException(); }
            public Certificate[] getServerCertificates() { throw new UnsupportedOperationException(); }
            public void connect() {}
            public void disconnect() {}
            public boolean usingProxy() { return false; }
        };
    }

    static void resume(File dir) throws Exception {
        byte[] body = new byte[163840];
        new Random(870).nextBytes(body);
        String hash = String.format("%064x",new java.math.BigInteger(1,MessageDigest.getInstance("SHA-256").digest(body)));
        File part = new File(dir,"update-"+hash+".part");
        Files.write(part.toPath(),Arrays.copyOf(body,5000));
        File result = UpdateTransfer.download(dir,"first","second",body.length,hash,p -> {},(url,offset) -> {
            check(offset == 5000);
            if (url.equals("first")) throw new IOException();
            check(url.equals("second"));
            return response(body,(int)offset,true);
        });
        check(Arrays.equals(body, Files.readAllBytes(result.toPath())) && !part.exists());
        Files.write(part.toPath(),new byte[2000]);
        result = UpdateTransfer.download(dir,"first","",body.length,hash,p -> {},(u,n) -> response(body,0,false));
        check(Arrays.equals(body, Files.readAllBytes(result.toPath())));
        body[0] ^= 1;
        try {
            UpdateTransfer.download(dir,"first","",body.length,hash,p -> {},(u,n) -> response(body,0,false));
            throw new AssertionError();
        } catch (IOException expected) { check(!part.exists()); }
    }

    public static void main(String[] args) throws Exception {
        Path root = Files.createTempDirectory("player-tools");
        try {
            gesture();
            profile(root.toFile());
            saves(root.toFile());
            resume(root.toFile());
            System.out.println("PASS gestures, graphics, FPS, save transactions, retry, fallback, integrity");
        } finally {
            try (java.util.stream.Stream<Path> paths = Files.walk(root)) {
                for (Iterator<Path> it = paths.sorted(Comparator.reverseOrder()).iterator();it.hasNext();)
                    Files.delete(it.next());
            }
        }
    }
}
