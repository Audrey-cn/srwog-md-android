package dev.wie.ps4recomp;

import java.io.File;
import java.nio.file.Files;

/** JVM test with android.jar on the classpath. No app, Vulkan driver or guest is loaded. */
public final class StartupPolicyTest {
    private static void check(boolean ok) { if (!ok) throw new AssertionError(); }

    private static String handled(String log) throws Exception {
        return CrashFrames.handled(new java.io.BufferedReader(new java.io.StringReader(log)),
                1234, 1000000, 1000500);
    }

    public static void main(String[] args) throws Exception {
        String caps = "|1|99|4206592|4206592|1|1|1|1|37";
        String q = "Adreno (TM) 840|5143" + caps;
        String m = "Mali-G2 Ultra NX|13b5" + caps;
        StartupPolicy adreno = new StartupPolicy(q, true);
        check(adreno.preferred.equals("turnip"));
        check(!new StartupPolicy(q, false).turnip);
        check(new StartupPolicy(q.replace("5143", "13b5"), true).preferred.equals("system"));
        StartupPolicy mali = new StartupPolicy(m, true);
        check(!mali.turnip && mali.preferred.equals("system"));
        check(mali.choose(0, "", "turnip", false).driver.equals("system"));
        check(adreno.choose(1, "", "", false).driver.equals("turnip"));
        check(adreno.choose(1, "turnip", "", false).driver.equals("system"));
        check(adreno.choose(1, "system", "", false).driver.equals("turnip"));
        check(adreno.choose(0, "", "system", true).safe);
        check(adreno.choose(0, "", "system", true).driver.equals("system"));
        check(mali.choose(1, "system", "", false).safe);
        check(mali.choose(1, "system", "", false).driver.equals("system"));
        check(mali.choose(2, "system", "", false) == null);
        StartupPolicy vivo = new StartupPolicy("Adreno (TM) 650|5143|6050002|2149539840|4206592|4198528|0|0|0|1|37", true);
        check(!vivo.system && vivo.turnip && vivo.choose(4, "turnip", "", false) == null);
        check(vivo.canRetryPolicy(false, false, true, false));
        check(!vivo.canRetryPolicy(true, false, true, false));
        check(!vivo.canRetryPolicy(false, false, false, true));
        check(!vivo.canRetryPolicy(false, false, false, false));
        check(adreno.canRetryPolicy(false, false, false, true));
        for (int i = 4; i < 11; i++) {
            String[] fields = m.split("\\|");
            fields[i] = "0";
            StartupPolicy bad = new StartupPolicy(String.join("|", fields), true);
            check(!bad.system && !bad.missing.isEmpty() && bad.choose(0, "", "", false) == null);
        }
        check(new StartupPolicy(q.replace("|37", "|-3"), true)
                .choose(1, "turnip", "", false).driver.equals("turnip"));
        for (int reason : new int[]{4,5,6}) check(StartupPolicy.crashed(reason, true));
        for (int reason : new int[]{3,9,10,11,15,16}) check(!StartupPolicy.crashed(reason, true));
        check(!StartupPolicy.crashed(-1, false) && StartupPolicy.crashed(-1, true));
        String line = "  1000.001  55 I M1C_TRACE: [PRESENT] flip=361 frames=120 composite=120 async=1";
        check(StartupPolicy.presented(line, 999999));
        check(!StartupPolicy.presented(line, 1000002));
        check(!StartupPolicy.presented(line.replace("361", "121"), 999999));
        check(!StartupPolicy.presented(line.replace("composite=120", "composite=0"), 999999));
        String trace = "queues=1 graphics=1 sparse=0\nGPU=5143:6050002";
        String head = trace;
        trace = "optional feature queries omitted=2\n" + trace;
        for (int i=0;i<60;i++) trace = StartupPolicy.appendTrace(trace, "completed step " + i);
        check(trace.startsWith(head) && trace.length() <= 640 && trace.endsWith("completed step 59"));
        check(trace.equals(StartupPolicy.appendTrace(trace,"completed step 59")));
        String host = "1000.123  1234  1240 E PS4CRASH: Host PC=0x801234 lr=0x4000 sp=0x8 fault=0x0 base=0x800000 dso=/data/private/libmain_compat.so sym=-+0x0\n";
        String sig = "1000.124  1234  1240 E PS4CRASH: signal=11 si_code=1 addr=0x0 rip=0x7 rsp=0x8\n";
        String both = host + sig;
        check(handled(both).equals("\n运行库记录  signal=11 si_code=1\nlibmain_compat.so +0x1234"));
        check(handled(host).isEmpty() && handled(both.replace(" 1234 ", " 1235 ")).isEmpty());
        check(handled(both.replace("1000.", "1001.")).isEmpty());
        check(handled(both.replace("1000.", "0999.")).isEmpty());
        check(handled(both.replace("base=0x800000", "base=0x0")).equals(handled(sig)));
        check(handled(both.replace("base=0x800000", "base=0x900000")).equals(handled(sig)));
        check(handled(host+sig.replace("1240 ", "1241 ")).equals(handled(sig)));
        check(handled(both.replace("libmain_compat.so", "private_file.txt")).equals(handled(sig)));
        File root = Files.createTempDirectory("startup-check").toRealPath().toFile();
        File save = new File(root, "saves/map.sav");
        File cache = new File(root, "cache/CUSA04712/first.spv");
        check(save.getParentFile().mkdirs() && save.createNewFile());
        check(cache.getParentFile().mkdirs() && cache.createNewFile());
        StartupSession.clearCaches(root);
        check(save.exists() && !cache.exists());
        File link = new File(root, "shader_cache");
        Files.createSymbolicLink(link.toPath(), save.getParentFile().toPath());
        try { StartupSession.clearCaches(root); throw new AssertionError(); }
        catch (java.io.IOException expected) { check(save.exists()); }
        check(link.delete() && save.delete() && save.getParentFile().delete());
        check(new File(root, "cache").delete() && root.delete());
    }
}
