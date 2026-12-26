package dev.wie.ps4recomp;

import android.content.SharedPreferences;
import java.io.*;
import java.lang.reflect.Proxy;
import java.nio.file.*;
import java.security.*;
import java.util.*;
import java.util.zip.*;
import org.json.JSONObject;
import static java.nio.charset.StandardCharsets.UTF_8;
import static dev.wie.ps4recomp.UpdateTest.reject;

// Host-only stand-in for the generated Gradle fields. Never part of the Android source set.
final class BuildConfig {
    static final String SRW_UPDATE_URL = "https://test.invalid/channel";
    static final String SRW_UPDATE_PUBLIC_KEY =
            Base64.getEncoder().encodeToString(UpdateLifecycleTest.keys.getPublic().getEncoded());
}

/** The test signs inert byte arrays with an ephemeral key. No ELF is ever loaded. */
public final class UpdateLifecycleTest {
    static final KeyPair keys = generate();
    private static KeyPair generate() {
        try {
            KeyPairGenerator gen = KeyPairGenerator.getInstance("RSA");
            gen.initialize(2048);
            return gen.generateKeyPair();
        } catch (GeneralSecurityException e) { throw new AssertionError(e); }
    }
    static final String APP = "dev.wie.ps4recomp.turnip";
    static final byte[] APK = new byte[100000];
    static byte[] archive;
    static JSONObject files = new JSONObject();

    static void check(boolean b) { if (!b) throw new AssertionError(); }
    static String hash(byte[] bytes) throws Exception {
        return HexFormat.of().formatHex(MessageDigest.getInstance("SHA-256").digest(bytes));
    }

    static void fixtures() throws Exception {
        ByteArrayOutputStream output = new ByteArrayOutputStream();
        try (ZipOutputStream zip = new ZipOutputStream(output)) {
            for (String name : NativeBundle.NAMES) {
                byte[] body = new byte[65536];
                new Random(name.hashCode()).nextBytes(body);
                System.arraycopy(new byte[]{127,69,76,70,2,1},0,body,0,6);
                System.arraycopy(new byte[]{3,0,(byte)183,0},0,body,16,4);
                files.put(name, new JSONObject().put("bytes",body.length).put("sha256",hash(body)));
                zip.putNextEntry(new ZipEntry(name));
                zip.write(body);
            }
        }
        archive = output.toByteArray();
    }

    static JSONObject payload(int revision) throws Exception {
        JSONObject config = new JSONObject().put("tapRadiusDp",28).put("tapGapMs",260)
                .put("safeModels","").put("systemModels","");
        JSONObject bundle = new JSONObject().put("baseCode",15).put("abi","arm64-v8a")
                .put("revision",revision).put("bytes",archive.length).put("sha256",hash(archive))
                .put("url","").put("files",new JSONObject(files.toString()));
        return new JSONObject().put("channel",BuildConfig.SRW_UPDATE_URL).put("package",APP)
                .put("schema",1).put("revision",revision).put("code",15).put("version","1.5.0-turnip")
                .put("minCode",15).put("maxCode",15).put("notes","Synthetic").put("url","")
                .put("bytes",APK.length).put("sha256",hash(APK)).put("config",config).put("native",bundle);
    }

    static ReleaseFeed sign(JSONObject record) throws Exception {
        return new ReleaseFeed(envelope(record), APP);
    }

    static String envelope(JSONObject record) throws Exception {
        Signature signer = Signature.getInstance("SHA256withRSA");
        signer.initSign(keys.getPrivate());
        byte[] data = record.toString().getBytes(UTF_8);
        signer.update(data);
        return new JSONObject().put("payload",Base64.getEncoder().encodeToString(data))
                .put("signature",Base64.getEncoder().encodeToString(signer.sign())).toString();
    }

    static SharedPreferences preferences() {
        Map<String,Object> values = new HashMap<>();
        ClassLoader loader = UpdateLifecycleTest.class.getClassLoader();
        return (SharedPreferences)Proxy.newProxyInstance(loader,new Class[]{SharedPreferences.class},
            (proxy, method, args) -> {
                if (method.getName().startsWith("get")) return values.getOrDefault(args[0],args[1]);
                if (!method.getName().equals("edit")) throw new AssertionError(method);
                Map<String,Object> delta = new HashMap<>();
                return Proxy.newProxyInstance(loader,new Class[]{SharedPreferences.Editor.class},(editor,m,a) -> {
                    if (m.getName().startsWith("put")) delta.put((String)a[0],a[1]);
                    else if (m.getName().equals("remove")) delta.put((String)a[0],null);
                    else if (m.getName().equals("commit") || m.getName().equals("apply")) {
                        delta.forEach((k,v)->{ if(v==null) values.remove(k); else values.put(k,v); });
                        return true;
                    } else throw new AssertionError(m);
                    return editor;
                });
            });
    }

    static void test(Path dir) throws Exception {
        fixtures();
        ReleaseFeed f = sign(payload(7));
        String manifest = Files.writeString(dir.resolve("update.json"),f.raw).toString();
        UpdateTest.main(new String[]{manifest, Files.write(dir.resolve("fixture.apk"),APK).toString()});
        NativeBundleTest.main(new String[]{manifest, Files.write(dir.resolve("fixture.zip"),archive).toString()});
        reject(() -> sign(payload(7).put("channel","https://test.invalid/other")));
        JSONObject unbound = payload(7);
        unbound.remove("channel");
        reject(() -> sign(unbound));
        SharedPreferences prefs = preferences();
        UpdateStore store = new UpdateStore(prefs,APP,15,"1.5.0-turnip");
        NativeUpdates modules = new NativeUpdates(store,dir.toFile(),dir.toFile(),dir.toFile());
        modules.prepare();
        reject(() -> store.accept(sign(payload(7).put("version","wrong"))));
        reject(() -> store.accept(sign(payload(7).put("minCode",14).put("maxCode",14))));
        store.accept(f);
        for (String name : NativeBundle.NAMES) {
            JSONObject invalid = payload(8);
            invalid.getJSONObject("native").getJSONObject("files").getJSONObject(name).put("sha256","0".repeat(64));
            ReleaseFeed bad = sign(invalid);
            reject(() -> modules.stage(bad,new ByteArrayInputStream(archive),n -> {}));
        }
        Path root = dir.resolve("native-updates");
        check(root.toFile().list().length == 0);
        Path abandoned = Files.createDirectory(root.resolve("incoming-dead-process"));
        Files.write(abandoned.resolve("snapshot.zip"),new byte[]{1});
        File staged = modules.stage(f,new ByteArrayInputStream(archive),n -> {});
        modules.prepare();
        check(!Files.exists(abandoned) && staged.exists());
        StartupSession.running = true;
        reject(() -> modules.activate(f,staged));
        StartupSession.running = false;
        check(!modules.active());
        modules.activate(f,staged);
        check(modules.active() && prefs.getBoolean("hotTrial",false));
        File signal = dir.resolve("vk_driver_state.txt").toFile();
        Files.writeString(signal.toPath(),"track=turnip pending=0");
        check(!StartupSession.sample(prefs,signal));
        prefs.edit().putBoolean("pending",true).commit();
        Files.writeString(signal.toPath(),"track=turnip pending=1");
        check(!StartupSession.sample(prefs,signal) && prefs.getBoolean("hotTrial",false));
        Files.writeString(signal.toPath(),"track=turnip pending=0");
        check(StartupSession.sample(prefs,signal));
        check("turnip".equals(prefs.getString("stable","")) && !prefs.getBoolean("pending",true));
        check(!prefs.getBoolean("hotTrial",false));
        File proven = modules.resolve(false,false);
        check(proven.isFile());
        ReleaseFeed next = sign(payload(8));
        store.accept(next);
        File candidate = modules.stage(next,new ByteArrayInputStream(archive),n -> {});
        modules.activate(next,candidate);
        check(!modules.resolve(false,false).equals(proven));
        modules.prepare();
        check(proven.isFile());
        SharedPreferences.Editor rollback = prefs.edit();
        UpdateStore.rollback(prefs,rollback);
        rollback.commit();
        modules.prepare();
        check(modules.resolve(false,false).equals(proven) && !modules.available(next));
        check(root.toFile().list().length==1);
        reject(() -> store.accept(f));
        ReleaseFeed third = sign(payload(9));
        store.accept(third);
        modules.activate(third,modules.stage(third,new ByteArrayInputStream(archive),n -> {}));
        Files.delete(root.resolve("v15-9").resolve(NativeBundle.COMPAT));
        reject(() -> modules.resolve(false,false));
        check(modules.resolve(false,false).equals(proven));
        InstallerArtifact one = new InstallerArtifact(dir.toFile(),Files.write(dir.resolve("a"),APK).toFile(),f);
        InstallerArtifact two = new InstallerArtifact(dir.toFile(),Files.write(dir.resolve("b"),APK).toFile(),next);
        check(!one.file.equals(two.file));
        one.verify();
        two.verify();
        reject(() -> InstallerArtifact.resolve(dir.toFile(),"../"+one.file.getName()));
        Files.delete(two.file.toPath());
        Files.write(two.file.toPath(),new byte[22]);
        check(two.file.setReadOnly());
        reject(two::verify);
        one.verify();
        System.out.println("PASS channel, all module digests, trial, confirmation, rollback, cleanup and installer isolation");
    }

    public static void main(String[] args) throws Exception {
        if (args.length == 1) {
            fixtures();
            Path out = Path.of(args[0]);
            Files.writeString(out.resolve("public.txt"),BuildConfig.SRW_UPDATE_PUBLIC_KEY);
            Files.write(out.resolve("test.zip"),archive);
            Files.write(out.resolve("title.sfo"),SaveReviewTest.metadata(null));
            Files.write(out.resolve("save.zip"),SaveReviewTest.zip(1,null,SaveReviewTest.B).readAllBytes());
            for (int i=7;i<=9;i++) {
                JSONObject data = payload(i).put("package","dev.wie.ps4recomp.launchertest")
                        .put("version","1.5.0");
                Files.writeString(out.resolve("trial"+i+".json"),envelope(data));
            }
            return;
        }
        Path dir = Files.createTempDirectory("signed-snapshots");
        try { test(dir); }
        finally {
            try (java.util.stream.Stream<Path> paths=Files.walk(dir)) {
                for (Path path : paths.sorted(Comparator.reverseOrder()).toArray(Path[]::new)) Files.delete(path);
            }
        }
    }
}
