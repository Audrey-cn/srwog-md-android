package dev.wie.ps4recomp;

import java.io.*;
import java.nio.file.*;
import java.util.*;
import java.security.*;
import java.util.zip.*;

/** Save slots of the CUSA04712 Android runtime. Only promote complete directories. */
final class SaveArchive {
    private static final String TITLE = "_____________________OG The Moon Dwellers [CUSA04712]";
    private static final String USER = "user_10000000";
    private static final String PREFIX = "saves/" + TITLE + "/" + USER + "/";
    private static final String SLOT = "SAVEDATA-OMI-(SYS|SCN[0-9]{14})";
    private static final int MAX = 64 << 20;
    final File root, current, backup;
    private final File work;
    private final Set<String> incoming = new TreeSet<>();
    private static final Set<File> active = new HashSet<>();
    private final Map<String,String> reviewed = new TreeMap<>();
    private final Map<String,String> staged = new TreeMap<>();
    static final class Changed extends IOException {}
    int conflicts;

    // Fingerprint all file names and contents, including files outside the export list.
    // New, deleted and empty slots are distinct. Never follow a link during review.
    private static String snapshot(File dir) throws IOException {
        if (Files.isSymbolicLink(dir.toPath())) throw new IOException();
        if (Files.notExists(dir.toPath())) return "missing";
        if (!dir.isDirectory()) throw new IOException();
        MessageDigest digest;
        try { digest = MessageDigest.getInstance("SHA-256"); }
        catch (NoSuchAlgorithmException e) { throw new IOException(e); }
        long available = MAX;
        try (DataOutputStream record = new DataOutputStream(new DigestOutputStream(
                new OutputStream() {
                    public void write(int b) {}
                    public void write(byte[] b, int off, int len) {}
                }, digest));
             java.util.stream.Stream<Path> paths = Files.walk(dir.toPath(), 8)) {
            Path[] entries = paths.limit(2049).sorted().toArray(Path[]::new);
            if (entries.length > 2048) throw new IOException();
            for (Path path : entries) {
                if (Files.isSymbolicLink(path)) throw new IOException();
                Path relative = dir.toPath().relativize(path);
                if (relative.getNameCount() >= 8) throw new IOException();
                record.writeUTF(relative.toString());
                if (Files.isDirectory(path)) { record.writeLong(-1); continue; }
                if (!Files.isRegularFile(path)) throw new IOException();
                long size = Files.size(path);
                record.writeLong(size);
                try (InputStream in = Files.newInputStream(path)) {
                    if (copy(in, record, available) != size) throw new IOException();
                }
                available -= size;
            }
        }
        return Base64.getEncoder().encodeToString(digest.digest());
    }

    private void revalidate() throws IOException {
        for (String name : incoming)
            if (!snapshot(new File(current,name)).equals(reviewed.get(name)) ||
                    !snapshot(new File(work,name)).equals(staged.get(name))) throw new Changed();
    }

    SaveArchive(File base) throws IOException {
        if (base == null) throw new IOException("Storage unavailable");
        root = base;
        current = new File(base, PREFIX);
        backup = new File(base, ".moon-previous");
        for (File dir = current; !dir.equals(root); dir = dir.getParentFile())
            if (Files.isSymbolicLink(dir.toPath())) throw new IOException("Invalid save path");
        if (Files.isSymbolicLink(backup.toPath())) throw new IOException("Invalid backup");
        work = new File(root, ".moon-transfer-" + UUID.randomUUID());
    }

    static synchronized void recover(File base) throws IOException {
        SaveArchive saves = new SaveArchive(base);
        File[] abandoned = base.listFiles(f -> f.getName().matches("\\.moon-transfer-[0-9a-f-]{36}"));
        if (abandoned != null) for (File f : abandoned)
            if (!active.contains(f)) remove(f);
        File displaced = new File(base, ".moon-swapping");
        if (!displaced.exists()) return;
        if (!displaced.isDirectory() || Files.isSymbolicLink(displaced.toPath())) throw new IOException();
        // Before publication, put the previous directory back. After publication,
        // finish rotating the backup. The source of a restore stays intact until then.
        if (!saves.current.exists()) {
            Files.move(displaced.toPath(), saves.current.toPath(), StandardCopyOption.ATOMIC_MOVE);
        } else {
            if (!saves.current.isDirectory()) throw new IOException();
            remove(saves.backup);
            Files.move(displaced.toPath(), saves.backup.toPath(), StandardCopyOption.ATOMIC_MOVE);
        }
    }

    static boolean valid(File dir) {
        return dir.isDirectory() && dir.getName().matches(SLOT)
                && new File(dir,"PARMDAT.SAV").length() > 0
                && new File(dir,"SYSFLAG.SAV").length() > 0 && new File(dir,"SYSDATA.SAV").length() > 0
                && (new File(dir,"sce_sys/param.bin").length() == 1328 || new File(dir,"sce_sys/param.sfo").length() == 1600);
    }

    List<String> slots() {
        List<String> slots = new ArrayList<>();
        File[] files = current.listFiles();
        if (files != null) for (File f : files) if (valid(f)) slots.add(f.getName());
        Collections.sort(slots, Collections.reverseOrder());
        return slots;
    }

    private static long copy(InputStream in, OutputStream out, long limit) throws IOException {
        byte[] buffer = new byte[32768];
        long count = 0;
        for (int n; (n = in.read(buffer)) != -1;) {
            if ((count += n) > limit || Thread.currentThread().isInterrupted()) throw new IOException("Save limit");
            out.write(buffer, 0, n);
        }
        return count;
    }

    private static void remove(File dir) throws IOException {
        if (Files.isSymbolicLink(dir.toPath())) throw new IOException("Invalid link");
        if (!dir.exists()) return;
        File[] items = dir.listFiles();
        if (items != null) for (File f : items) remove(f);
        Files.delete(dir.toPath());
    }

    private static void duplicate(File dir, File out) throws IOException {
        if (Files.isSymbolicLink(dir.toPath())) throw new IOException("Invalid link");
        if (dir.isDirectory()) {
            Files.createDirectory(out.toPath());
            File[] files = dir.listFiles();
            if (files == null) throw new IOException();
            for (File f : files) duplicate(f, new File(out,f.getName()));
        } else {
            if (!dir.isFile()) throw new IOException();
            Files.copy(dir.toPath(), out.toPath());
        }
        out.setLastModified(dir.lastModified());
    }

    private static boolean allowed(String file) {
        return file.matches("(PARMDAT|MAPDATA|SYSDATA|SYSFLAG)\\.SAV|sce_sys/(param\\.(sfo|bin)|icon0\\.png)");
    }

    void exportZip(OutputStream output, String slot) throws IOException {
        synchronized (SaveArchive.class) { exportLocked(output, slot); }
    }

    private void exportLocked(OutputStream output, String slot) throws IOException {
        List<String> names = slots();
        if (names.isEmpty() || (slot != null && !names.contains(slot))) throw new IOException("Empty");
        long remaining = MAX;
        try (ZipOutputStream zip = new ZipOutputStream(new BufferedOutputStream(output))) {
            for (String name : names) {
                if (slot != null && !slot.equals(name)) continue;
                File dir = new File(current, name);
                try (java.util.stream.Stream<Path> paths = Files.walk(dir.toPath())) {
                    for (Iterator<Path> it = paths.iterator(); it.hasNext();) {
                        Path path = it.next();
                        if (Files.isSymbolicLink(path)) throw new IOException();
                        if (Files.isDirectory(path)) continue;
                        String file = dir.toPath().relativize(path).toString();
                        if (!allowed(file) || !Files.isRegularFile(path)) throw new IOException("Unknown file");
                        ZipEntry entry = new ZipEntry(PREFIX + name + "/" + file);
                        entry.setTime(path.toFile().lastModified());
                        zip.putNextEntry(entry);
                        try (InputStream in = Files.newInputStream(path)) {
                            remaining -= copy(in, zip, Math.min(remaining, 8 << 20));
                        }
                        zip.closeEntry();
                    }
                }
            }
        }
    }

    // The archive is bounded both before and after decompression. Read the
    // central directory as well, so a truncated transfer cannot overwrite saves.
    int preview(InputStream input) throws IOException {
        synchronized (SaveArchive.class) {
            discard();
            recover(root);
            active.add(work);
        }
        try { return extract(input); }
        catch (IOException | RuntimeException e) { discard(); throw e; }
    }

    private int extract(InputStream input) throws IOException {
        if (!work.mkdir()) throw new IOException();
        File archive = new File(work, "incoming.zip");
        try (OutputStream out = new FileOutputStream(archive)) { copy(input, out, MAX + (1 << 20)); }
        long remaining = MAX;
        try (ZipFile zip = new ZipFile(archive)) {
            if (zip.size() > 2048) throw new IOException("Too many entries");
            for (Enumeration<? extends ZipEntry> en = zip.entries(); en.hasMoreElements();) {
                ZipEntry e = en.nextElement();
                String path = e.getName();
                if (path.contains("..") || path.startsWith("/") || path.contains("\\")) throw new IOException();
                if (e.isDirectory()) continue;
                if (path.startsWith(PREFIX)) path = path.substring(PREFIX.length());
                int slash = path.indexOf('/');
                if (slash < 0) throw new IOException();
                String slot = path.substring(0, slash), file = path.substring(slash+1);
                if (!slot.matches(SLOT) || !allowed(file)) throw new IOException("Wrong game");
                File dest = new File(work, path);
                Files.createDirectories(dest.getParentFile().toPath());
                if (!dest.createNewFile()) throw new IOException("Duplicate");
                CRC32 crc = new CRC32();
                try (InputStream in = new CheckedInputStream(zip.getInputStream(e), crc);
                     OutputStream out = new FileOutputStream(dest)) {
                    long n = copy(in, out, Math.min(remaining, 8 << 20));
                    if (n != e.getSize() || crc.getValue() != e.getCrc()) throw new IOException("Bad save");
                    remaining -= n;
                }
                if (e.getTime() > 0) dest.setLastModified(e.getTime());
                incoming.add(slot);
            }
        }
        if (incoming.isEmpty()) throw new IOException("No slots");
        for (String name : incoming) {
            File dir = new File(work, name);
            if (!valid(dir)) throw new IOException("Incomplete slot");
            File sfo = new File(dir, "sce_sys/param.sfo");
            if (sfo.exists()) SaveMetadata.check(sfo, name);
            File bin = new File(dir,"sce_sys/param.bin");
            if (bin.exists() && bin.length() != 1328) throw new IOException("Invalid binary metadata");
            dir.setLastModified(new File(dir, "PARMDAT.SAV").lastModified());
            staged.put(name, snapshot(dir));
        }
        synchronized (SaveArchive.class) {
            for (String name : incoming) {
                String state = snapshot(new File(current, name));
                reviewed.put(name, state);
                if (!"missing".equals(state)) conflicts++;
            }
        }
        return incoming.size();
    }

    String conflictNames() {
        List<String> names = new ArrayList<>();
        for (Map.Entry<String,String> entry : reviewed.entrySet())
            if (!"missing".equals(entry.getValue())) names.add(entry.getKey());
        return String.join("\n", names);
    }

    int count() { return incoming.size(); }

    boolean hasSystem() { return incoming.contains("SAVEDATA-OMI-SYS"); }

    void discard() throws IOException {
        synchronized (SaveArchive.class) {
            incoming.clear();
            reviewed.clear();
            staged.clear();
            conflicts = 0;
            active.remove(work);
            remove(work);
        }
    }

    // Called with the app-wide save transaction lock held, outside gameplay.
    void commit(boolean restore, boolean overwrite) throws IOException {
        synchronized (SaveArchive.class) {
            try { promote(restore, overwrite); }
            finally { discard(); }
        }
    }

    private void promote(boolean restore, boolean overwrite) throws IOException {
        recover(root);
        active.add(work);
        if (!restore) revalidate();
        if (restore && !backup.isDirectory()) throw new IOException("No backup");
        if (!restore && incoming.isEmpty()) throw new IOException();
        Files.createDirectories(current.getParentFile().toPath());
        Files.createDirectories(work.toPath());
        File next = new File(work,"next");
        remove(next);
        if (restore) duplicate(backup, next);
        else {
            if (current.exists()) duplicate(current, next);
            else Files.createDirectory(next.toPath());
            int changed = 0;
            for (String name : incoming) {
                File slot = new File(next, name);
                if (slot.exists() && !overwrite) continue;
                remove(slot);
                duplicate(new File(work, name), slot);
                if (!snapshot(slot).equals(staged.get(name))) throw new Changed();
                changed++;
            }
            revalidate();
            if (changed == 0) throw new IOException("No new slots");
        }
        if (current.exists())
            Files.move(current.toPath(), new File(root, ".moon-swapping").toPath(), StandardCopyOption.ATOMIC_MOVE);
        try {
            Files.move(next.toPath(), current.toPath(), StandardCopyOption.ATOMIC_MOVE);
        } finally { recover(root); }
    }
}
