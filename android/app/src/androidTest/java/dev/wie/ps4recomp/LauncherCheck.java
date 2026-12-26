package dev.wie.ps4recomp;

import android.app.Instrumentation;
import android.content.Context;
import android.os.Bundle;
import android.util.Log;
import java.io.*;
import java.nio.file.Files;
import java.nio.charset.StandardCharsets;
import java.util.Arrays;
import java.util.zip.*;

/** Run only in the dedicated asset-free debug package. Never load fixture modules. */
public final class LauncherCheck extends Instrumentation {
    private String phase;
    private Context app;
    private UpdateStore store;
    private NativeUpdates updates;
    private File files;
    private StartupSession session;

    @Override public void onCreate(Bundle args) {
        super.onCreate(args);
        phase = args.getString("phase");
        start();
    }

    private static void check(boolean ok) { if (!ok) throw new AssertionError(); }

    private File stage(int revision, boolean activate) throws Exception {
        byte[] raw = Files.readAllBytes(new File(files,"trial"+revision+".json").toPath());
        ReleaseFeed f = new ReleaseFeed(new String(raw,StandardCharsets.UTF_8),store.app);
        store.accept(f);
        File dir;
        try (InputStream in = new FileInputStream(new File(files,"test.zip"))) {
            dir = updates.stage(f,in,n -> {});
        }
        if (activate) updates.activate(f,dir);
        return dir;
    }

    private void saves() throws Exception {
        String slot = "SAVEDATA-OMI-SYS";
        SaveArchive saves = new SaveArchive(app.getExternalFilesDir(null));
        for (int value=1;value<=2;value++) {
            ByteArrayOutputStream bytes = new ByteArrayOutputStream();
            try (ZipOutputStream zip = new ZipOutputStream(bytes)) {
                for (String name : new String[]{"PARMDAT.SAV","SYSFLAG.SAV","SYSDATA.SAV","sce_sys/param.bin"}) {
                    zip.putNextEntry(new ZipEntry(slot+"/"+name));
                    zip.write(name.endsWith("bin") ? new byte[1328] : new byte[]{(byte)value});
                }
            }
            check(saves.preview(new ByteArrayInputStream(bytes.toByteArray()))==1);
            saves.commit(false,true);
        }
        saves.commit(true,true);
        check(Files.readAllBytes(new File(saves.current,slot+"/PARMDAT.SAV").toPath())[0]==1);
        ByteArrayOutputStream exported = new ByteArrayOutputStream();
        saves.exportZip(exported,null);
        check(saves.preview(new ByteArrayInputStream(exported.toByteArray()))==1 && saves.conflicts==1);
        saves.discard();
    }

    private StartupActivity settings() {
        android.content.Intent intent = new android.content.Intent(app, StartupActivity.class)
                .setAction("dev.wie.ps4recomp.SETTINGS").addFlags(android.content.Intent.FLAG_ACTIVITY_NEW_TASK);
        return (StartupActivity)startActivitySync(intent);
    }

    private void finishLauncher(StartupActivity activity) throws Exception {
        runOnMainSync(activity::finish);
        check(activity.worker.awaitTermination(5, java.util.concurrent.TimeUnit.SECONDS));
        waitForIdleSync();
        check(activity.isDestroyed());
    }

    private void settingsTrial(boolean upgrade) throws Exception {
        // Only the disposable launchertest package reaches this fixture.
        android.content.SharedPreferences.Editor reset = store.prefs.edit().clear();
        if (upgrade) reset.putInt("hotCode",store.code-1).putInt("runtimeCode",store.code-1);
        check(reset.commit());
        StartupActivity activity = settings();
        try {
            stage(7,true);
            check(store.prefs.getInt("hotCode",0)==store.code && store.prefs.getInt("runtimeCode",0)==store.code);
            check(store.prefs.getBoolean("hotTrial",false) && updates.resolve(false,false).isFile());
        } finally { finishLauncher(activity); }
    }

    private void checkTrial() throws Exception {
        File slot = new File(app.getNoBackupFilesDir(),"native-updates/v"+store.code+"-7");
        check(store.prefs.getInt("hotCode",0)==store.code && store.prefs.getInt("runtimeCode",0)==store.code);
        check(store.prefs.getBoolean("hotTrial",false) && slot.isDirectory());
        check(slot.equals(updates.resolve(false,false).getParentFile()));
        check(slot.equals(updates.resolve(true,false).getParentFile()));
    }

    private File titleFixture(String mode) throws Exception {
        File root = GameLocation.current(app);
        for (String name : new String[]{"guest_image.bin","app0/archive/common.zpsarc",
                "app0/archive/battle.zpsarc","app0/movie/mv_archive.slim.cpk"}) {
            File part = new File(root,name);
            Files.createDirectories(part.getParentFile().toPath());
            Files.write(part.toPath(),new byte[]{1});
        }
        File sfo = new File(root,"app0/sce_sys/param.sfo");
        Files.createDirectories(sfo.getParentFile().toPath());
        byte[] title = Files.readAllBytes(new File(files,"title.sfo").toPath());
        Files.write(sfo.toPath(),title);
        check(GameArchive.ready(root));
        if (mode.equals("missing")) Files.delete(sfo.toPath());
        if (mode.equals("mismatch")) {
            int id = new String(title,StandardCharsets.ISO_8859_1).indexOf("CUSA04712");
            check(id>=0);
            title[id+8]='3';
            Files.write(sfo.toPath(),title);
        }
        return root;
    }

    private void lostTitle() throws Exception {
        check(store.prefs.edit().putBoolean("mediaRoot",phase.equals("mismatch"))
                .putString("probe","Synthetic|13b5|1|99|4206592|4206592|1|1|1|1|37")
                .putString("stable","system").putBoolean("automatic",false).commit());
        File root = titleFixture(phase);
        check(!GameArchive.ready(root));
        StartupPolicy.Plan cached = session.auto(new StartupPolicy(session.value("probe"),false));
        check(cached!=null && "system".equals(cached.driver));
        try {
            session.prepare(cached);
            throw new AssertionError("Accepted a cached plan with "+phase+" title metadata");
        } catch (IOException expected) {
            check(!StartupSession.running && !store.prefs.getBoolean("pending",false));
        }
        // Trigger Android's real cold Activity entry. Missing files must redirect before SDL.
        ActivityMonitor monitor = addMonitor(StartupActivity.class.getName(),null,false);
        try {
            app.startActivity(new android.content.Intent(app,MainActivity.class)
                    .addFlags(android.content.Intent.FLAG_ACTIVITY_NEW_TASK));
            StartupActivity launcher = (StartupActivity)monitor.waitForActivityWithTimeout(6000);
            check(launcher!=null);
            waitForIdleSync();
            check(!StartupSession.running && !store.prefs.getBoolean("pending",false));
            java.lang.reflect.Field created = org.libsdl.app.SDLActivity.class.getDeclaredField("mActivityCreated");
            created.setAccessible(true);
            check(!created.getBoolean(null));
            finishLauncher(launcher);
        } finally { removeMonitor(monitor); }
    }

    private static android.widget.Button findButton(android.view.View view, String label) {
        if (view instanceof android.widget.Button && label.contentEquals(((android.widget.Button)view).getText()))
            return (android.widget.Button)view;
        if (view instanceof android.view.ViewGroup) {
            android.view.ViewGroup group = (android.view.ViewGroup)view;
            for (int n=0; n<group.getChildCount(); n++) {
                android.widget.Button found = findButton(group.getChildAt(n),label);
                if (found!=null) return found;
            }
        }
        return null;
    }

    private void cancelPreview() throws Exception {
        File root = app.getExternalFilesDir(null);
        StartupActivity activity = settings();
        SaveArchive candidate = new SaveArchive(root);
        byte[] zip = Files.readAllBytes(new File(files,"save.zip").toPath());
        check(candidate.preview(new ByteArrayInputStream(zip))==1);
        // Inject the file-picker result at the preview boundary, then use real UI callbacks.
        java.lang.reflect.Field owner = PlayerTools.class.getDeclaredField("pending");
        owner.setAccessible(true);
        SavePreview preview = (SavePreview)owner.get(activity.tools);
        preview.offer(candidate);
        java.lang.reflect.Method show = PlayerTools.class.getDeclaredMethod("preview");
        show.setAccessible(true);
        java.lang.reflect.Field busy = PlayerTools.class.getDeclaredField("transferring");
        busy.setAccessible(true);
        runOnMainSync(() -> {
            try {
                show.invoke(activity.tools);
                busy.setBoolean(null,phase.startsWith("busy"));
                if (phase.endsWith("Cancel")) check(findButton(activity.column,"取消").performClick());
                if (phase.endsWith("Back")) activity.onBackPressed();
            } catch (ReflectiveOperationException failure) { throw new AssertionError(failure); }
        });
        busy.setBoolean(null,false);
        if (phase.equals("busyCancel")) check(preview.get()==candidate);
        finishLauncher(activity);
        check(preview.get()==null);
        SaveArchive.recover(root);
        File[] leftovers = root.listFiles(f->f.getName().startsWith(".moon-transfer-"));
        if (leftovers==null || leftovers.length!=0) throw new AssertionError("Leaked preview after "+phase);
        check(!new File(candidate.current,"SAVEDATA-OMI-SYS").exists());
    }

    private void runPhase() throws Exception {
        app = getTargetContext();
        check("dev.wie.ps4recomp.launchertest".equals(app.getPackageName()));
        check("https://test.invalid/channel".equals(ReleaseFeed.CHANNEL));
        files = app.getFilesDir();
        session = new StartupSession(app);
        store = new UpdateStore(app);
        updates = new NativeUpdates(app);
        switch (phase) {
            case "files": case "media":
                check(GameLocation.media(app)==phase.equals("media"));
                File root = GameLocation.current(app);
                if (!GameArchive.ready(root)) throw new AssertionError("Unreadable debug data: "+root);
                check(Arrays.equals(Files.readAllBytes(new File(root,"guest_image.bin").toPath()),
                        phase.getBytes(StandardCharsets.US_ASCII)));
                for (String name : new String[]{"archive/common.zpsarc","archive/battle.zpsarc","movie/mv_archive.slim.cpk"})
                    check(Arrays.equals(Files.readAllBytes(new File(root,"app0/"+name).toPath()),
                            "fixture".getBytes(StandardCharsets.US_ASCII)));
                check(!new File(root,"app0/guest_image.bin").exists());
                // The location picker creates the media directory before saving the preference.
                if (phase.equals("files")) check(GameLocation.shared(app)!=null);
                check(store.prefs.edit().putBoolean("mediaRoot",phase.equals("files")).commit());
                return;
            case "missing": case "mismatch": lostTitle(); return;
            case "busyCancel": case "busyBack": case "idleCancel": case "idleBack": case "destroy":
                cancelPreview(); return;
            case "fresh": case "upgrade": settingsTrial(phase.equals("upgrade")); return;
        }
        session.reconcile();
        store.prepare();
        updates.prepare();
        File signal = new File(files,"vk_driver_state.txt");
        File nativeRoot = new File(app.getNoBackupFilesDir(),"native-updates");
        switch (phase) {
            case "relaunch": checkTrial(); break;
            case "trial":
                checkTrial();
                titleFixture("valid");
                saves();
                session.prepare(new StartupPolicy.Plan("system",true));
                check("1".equals(System.getenv("PS4RT_COMPAT")));
                check("0".equals(System.getenv("PS4RT_ASYNC_PRESENT")));
                Files.write(signal.toPath(),"track=system pending=0".getBytes(StandardCharsets.US_ASCII));
                break;
            case "confirm":
                check(!store.prefs.getBoolean("hotTrial",false) && "system".equals(session.value("stable")));
                check(updates.resolve(true,false).getParentFile().getName().equals("v15-7"));
                stage(8,true);
                session.prepare(new StartupPolicy.Plan("system",false));
                check(!"1".equals(System.getenv("PS4RT_COMPAT")));
                check(!signal.exists());
                session.vulkan("synthetic startup failure",true);
                break;
            case "rollback":
                check(updates.resolve(false,false).getParentFile().getName().equals("v15-7"));
                check(store.prefs.getInt("hotFailed",0)==8);
                check(stage(9,false).isDirectory());
                break;
            case "cleanup":
                check(Arrays.equals(nativeRoot.list(), new String[]{"v15-7"}));
                check(updates.resolve(true,false).isFile());
                break;
            default: throw new AssertionError("Unknown phase");
        }
    }

    @Override public void onStart() {
        Bundle result = new Bundle();
        try {
            runPhase();
            result.putString("result","PASS "+phase);
            finish(-1,result);
        } catch (Throwable t) {
            result.putString("failure", Log.getStackTraceString(t));
            finish(0,result);
        }
    }
}
