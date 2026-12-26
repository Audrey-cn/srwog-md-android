package dev.wie.ps4recomp;

import java.io.*;
import java.nio.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.*;

/** Validate PSF tables and the identity used by this title's save namespace. */
final class SaveMetadata {
    private static void require(boolean valid) throws IOException {
        if (!valid) throw new IOException("Invalid PSF metadata");
    }

    static void check(File file, String slot) throws IOException {
        long size = file.length();
        require(file.isFile() && !Files.isSymbolicLink(file.toPath()) && size >= 20
                && (slot == null ? size <= 65536 : size == 1600));
        byte[] raw = new byte[(int)size];
        try (DataInputStream in = new DataInputStream(new FileInputStream(file))) {
            in.readFully(raw);
            require(in.read() == -1);
        }
        ByteBuffer b = ByteBuffer.wrap(raw).order(ByteOrder.LITTLE_ENDIAN);
        require(b.getInt() == 0x46535000 && b.getInt() == 0x101);
        int keys = b.getInt(), data = b.getInt(), count = b.getInt();
        require(count > 0 && count <= (size - 20)/16 && keys >= 20 + count * 16
                && keys < data && data < size && (data & 3) == 0);
        Set<String> names = new HashSet<>();
        BitSet used = new BitSet(raw.length);
        for (int i=0; i<count; i++) {
            int k = keys + Short.toUnsignedInt(b.getShort());
            int format = Short.toUnsignedInt(b.getShort());
            int length = b.getInt(), capacity = b.getInt(), offset = b.getInt();
            require(k < data && (k == keys || raw[k-1] == 0) && length >= 0 && length <= capacity
                    && capacity > 0 && offset >= 0 && (offset & 3) == 0 && offset <= size-data-capacity);
            int end = k;
            while (end < data && raw[end] != 0) end++;
            require(end > k && end < data);
            String name = new String(raw,k,end-k,StandardCharsets.US_ASCII);
            require(names.add(name));
            int start = data + offset, next = used.nextSetBit(start);
            require(next < 0 || next >= start + capacity);
            used.set(start, start+capacity);
            require(format == 4 || format == 0x204 || (format == 0x404 && length == 4 && capacity == 4));
            String value = null;
            if (format == 0x204) {
                require(length > 0 && raw[start+length-1] == 0);
                value = StandardCharsets.UTF_8.newDecoder().decode(ByteBuffer.wrap(raw,start,length-1)).toString();
                require(value.indexOf(0) < 0);
            }
            if ("TITLE_ID".equals(name)) require("CUSA04712".equals(value));
            if (slot == null) {
                if ("TITLE".equals(name)) require("超級機器人大戰OG The Moon Dwellers".equals(value));
                continue;
            }
            switch (name) {
                case "SAVEDATA_DIRECTORY": require(slot.equals(value) && capacity == 32); break;
                case "ACCOUNT_ID": case "SAVEDATA_BLOCKS": require(format == 4 && length == 8 && capacity == 8); break;
                case "SAVEDATA_LIST_PARAM": require(format == 0x404); break;
                case "MAINTITLE": case "SUBTITLE": require(value != null && capacity == 128); break;
                case "DETAIL": require(value != null && capacity == 1024); break;
                case "TITLE_ID": require(capacity == 16); break;
                default: throw new IOException("Unexpected save field");
            }
        }
        require(names.contains("TITLE_ID") && (slot == null ? names.contains("TITLE") : count == 8));
    }
}
