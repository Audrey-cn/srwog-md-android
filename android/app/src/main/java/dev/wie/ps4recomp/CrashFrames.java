package dev.wie.ps4recomp;

import java.io.*;
import java.nio.ByteBuffer;
import java.util.*;

/** Extract only module names and relative PCs from Android's native tombstone.proto. */
final class CrashFrames {
    private static long number(ByteBuffer in) throws IOException {
        long n = 0;
        for (int shift = 0; shift < 64; shift += 7) {
            int b = in.get() & 255;
            n |= (long)(b & 127) << shift;
            if (b < 128) return n;
        }
        throw new IOException();
    }
    interface Visit { void field(int id, long n, ByteBuffer bytes) throws IOException; }
    private static void scan(ByteBuffer in, Visit visitor) throws IOException {
        while (in.hasRemaining()) {
            int tag = (int)number(in);
            switch (tag & 7) {
                case 0: visitor.field(tag >>> 3, number(in), null); break;
                case 1: in.getLong(); break;
                case 5: in.getInt(); break;
                case 2:
                    long length = number(in);
                    if (length < 0 || length > in.remaining()) throw new IOException();
                    ByteBuffer sub = in.slice();
                    sub.limit((int)length);
                    in.position(in.position() + (int)length);
                    visitor.field(tag >>> 3, 0, sub);
                    break;
                default: throw new IOException();
            }
        }
    }
    static String extract(InputStream stream) {
        if (stream == null) return "";
        try (InputStream in = stream) {
            byte[] data = new byte[4 * 1024 * 1024];
            int used = 0;
            while (used < data.length) {
                int n = in.read(data, used, data.length-used);
                if (n <= 0) break;
                used += n;
            }
            if (used == data.length) return "";
            long[] tid = {0};
            List<ByteBuffer> threads = new ArrayList<>();
            scan(ByteBuffer.wrap(data,0,used), (id,n,b) -> {
                if (id == 6) tid[0] = n;
                if (id == 16 && b != null && threads.size() < 512) threads.add(b);
            });
            StringBuilder result = new StringBuilder();
            for (ByteBuffer entry: threads) {
                long[] key = {-1};
                ByteBuffer[] thread = {null};
                scan(entry, (id,n,b) -> { if (id == 1) key[0]=n; if (id == 2) thread[0]=b; });
                if (tid[0] == 0 || key[0] != tid[0] || thread[0] == null) continue;
                scan(thread[0], (id,n,b) -> {
                    if (id != 4 || b == null || result.length() > 220) return;
                    long[] pc = {0};
                    String[] file = {""};
                    scan(b, (field,value,bytes) -> {
                        if (field == 1) pc[0]=value;
                        if (field == 6 && bytes != null && bytes.remaining() < 1024) {
                            String path = java.nio.charset.StandardCharsets.UTF_8.decode(bytes).toString();
                            file[0] = path.substring(path.lastIndexOf('/')+1);
                        }
                    });
                    if (file[0].matches("lib[0-9A-Za-z_.+-]{1,64}\\.so"))
                        result.append("\n").append(file[0]).append(" +0x").append(Long.toHexString(pc[0]));
                });
                break;
            }
            return result.toString();
        } catch (IOException | RuntimeException ex) { return ""; }
    }
}
