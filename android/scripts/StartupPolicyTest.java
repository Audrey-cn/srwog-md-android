package dev.wie.ps4recomp;

import java.io.File;
import java.nio.file.Files;

/** JVM test with android.jar on the classpath. No app, Vulkan driver or guest is loaded. */
public final class StartupPolicyTest {
    private static void check(boolean ok) { if (!ok) throw new AssertionError(); }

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
