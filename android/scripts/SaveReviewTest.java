package dev.wie.ps4recomp;

import java.io.*;
import java.nio.*;
import java.nio.file.*;
import java.util.*;
import java.util.zip.*;
import static java.nio.charset.StandardCharsets.UTF_8;

public final class SaveReviewTest {
    static final String A = "SAVEDATA-OMI-SCN26121623285210", B = "SAVEDATA-OMI-SYS";
    static void check(boolean ok) { if (!ok) throw new AssertionError(); }
    static byte[] metadata(String slot) {
        ByteBuffer b = ByteBuffer.allocate(slot == null ? 512 : 1600).order(ByteOrder.LITTLE_ENDIAN);
        String[] keys = slot == null ? new String[]{"TITLE_ID","TITLE"} :
            new String[]{"TITLE_ID","SAVEDATA_DIRECTORY","ACCOUNT_ID","DETAIL","MAINTITLE","SAVEDATA_BLOCKS","SAVEDATA_LIST_PARAM","SUBTITLE"};
        int key = 20 + 16 * keys.length, data = slot == null ? 128 : 252;
        b.putInt(0x46535000).putInt(0x101).putInt(key).putInt(data).putInt(keys.length);
        int k=0, d=0;
        for (String name : keys) {
            byte[] label = (name+"\0").getBytes(UTF_8);
            int fmt=0x204;
            byte[] value = "x\0".getBytes(UTF_8);
            int cap = 128;
            switch (name) {
                case "TITLE_ID": value="CUSA04712\0".getBytes(UTF_8); cap=16; break;
                case "TITLE": value="超級機器人大戰OG The Moon Dwellers\0".getBytes(UTF_8); break;
                case "SAVEDATA_DIRECTORY": value=(slot+"\0").getBytes(UTF_8); cap=32; break;
                case "ACCOUNT_ID": case "SAVEDATA_BLOCKS": fmt=4; value=new byte[cap=8]; break;
                case "DETAIL": cap=1024; break;
                case "SAVEDATA_LIST_PARAM": fmt=0x404; value=new byte[cap=4]; break;
            }
            b.putShort((short)k).putShort((short)fmt).putInt(value.length).putInt(cap).putInt(d);
            System.arraycopy(label,0,b.array(),key+k,label.length);
            System.arraycopy(value,0,b.array(),data+d,value.length);
            k+=label.length; d+=cap;
        }
        return b.array();
    }
    static InputStream zip(int payload, byte[] meta, String... slots) throws Exception {
        ByteArrayOutputStream bytes=new ByteArrayOutputStream();
        try (ZipOutputStream z=new ZipOutputStream(bytes)) {
            for (String slot : slots) {
                for (String f : new String[]{"PARMDAT.SAV","SYSDATA.SAV","SYSFLAG.SAV","sce_sys/param.sfo"}) {
                    z.putNextEntry(new ZipEntry(slot+"/"+f));
                    z.write(f.startsWith("sce") ? (meta==null ? metadata(slot) : meta) : new byte[]{(byte)payload});
                }
            }
        }
        return new ByteArrayInputStream(bytes.toByteArray());
    }
    static void install(File root,int value,String slot) throws Exception {
        SaveArchive a=new SaveArchive(root);
        a.preview(zip(value,null,slot));
        a.commit(false,true);
        a.discard();
    }
    static void test(File root) throws Exception {
        install(root,1,A);
        SaveArchive a=new SaveArchive(root);
        Path first=a.current.toPath().resolve(A+"/PARMDAT.SAV");
        Path second=a.current.toPath().resolve(B+"/PARMDAT.SAV");
        check(a.preview(zip(2,null,A,B))==2 && a.conflicts==1);
        install(root,3,B);
        try { a.commit(false,true); throw new AssertionError("Stale confirmation overwrote new slot"); }
        catch (IOException expected) { check(Files.readAllBytes(first)[0]==1 && Files.readAllBytes(second)[0]==3); }
        a.preview(zip(2,null,A));
        Files.write(first,new byte[]{4});
        try { a.commit(false,true); throw new AssertionError("Changed slot"); }
        catch (IOException expected) { check(Files.readAllBytes(first)[0]==4); }
        for (int offset : new int[]{8,12,16,20,24,28,32,252}) {
            byte[] bad=metadata(A);
            ByteBuffer.wrap(bad).putInt(offset,offset==8 ? 0 : -1);
            try { a.preview(zip(9,bad,A)); throw new AssertionError("Invalid SFO accepted at "+offset); }
            catch(IOException expected) { check(Files.readAllBytes(first)[0]==4); }
        }
        try { a.preview(zip(2,metadata(B),A)); throw new AssertionError("Wrong slot"); }
        catch(IOException expected) { check(Files.readAllBytes(first)[0]==4); }
        a.discard();
        SavePreview owner = new SavePreview();
        a.preview(zip(2,null,A));
        owner.offer(a);
        check(owner.take(a) && !owner.take(a));
        a.discard();
        a.preview(zip(2,null,A));
        owner.offer(a);
        owner.close(Runnable::run);
        check(owner.get()==null && a.count()==0);
        a.preview(zip(2,null,A));
        try { owner.offer(a); throw new AssertionError("Destroyed owner"); }
        catch(IOException expected) { check(a.count()==0); }
        File stale = new File(root,".moon-transfer-"+UUID.randomUUID());
        check(stale.mkdir() && new File(stale,"incoming.zip").createNewFile());
        a.preview(zip(2,null,A));
        SaveArchive.recover(root);
        check(!stale.exists() && a.count()==1);
        a.discard();
        check(root.listFiles(f -> f.getName().startsWith(".moon-transfer-")).length==0);
    }
    public static void main(String[] args) throws Exception {
        Path root=Files.createTempDirectory("save-review");
        try { test(root.toFile()); }
        finally {
            try (java.util.stream.Stream<Path> paths=Files.walk(root)) {
                for (Path path:paths.sorted(Comparator.reverseOrder()).toArray(Path[]::new)) Files.delete(path);
            }
        }
        System.out.println("PASS save confirmation and metadata");
    }
}
