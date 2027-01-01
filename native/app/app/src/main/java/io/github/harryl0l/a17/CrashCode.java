package io.github.harryl0l.a17;

import java.io.IOException;
import java.io.RandomAccessFile;
import java.util.List;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/**
 * The instructions around the last native crash of an app, for the log: what it
 * was asking for when it gave up, which the crash report itself doesn't say
 * (Payback 3: "no such memory type", but not which). Only code, no memory.
 */
final class CrashCode {
    // "#02 pc 00000000001631e4  /data/…/x.apk!liby.so (offset 0x16c000) (…)"
    private static final Pattern FRAME = Pattern.compile(
            "#(\\d+) pc ([0-9a-f]+)  (/\\S*/data/app/[^\\s!]+)(?:!(\\S+))?(?: \\(offset 0x([0-9a-f]+)\\))?");
    private static final int BEFORE = 1536, AFTER = 64, FRAMES = 5;

    static String of(List<String> log) {
        // the last list of frames with one of an app's own libraries in it
        int start = -1, list = -1;
        for (int i = 0; i < log.size(); i++) {
            if (!log.get(i).contains(" F DEBUG")) continue;
            if (log.get(i).contains("#00 pc ")) list = i;
            if (list >= 0 && FRAME.matcher(log.get(i)).find()) start = list;
        }
        StringBuilder sb = new StringBuilder();
        if (start < 0) return "";
        int n = 0;
        for (int i = start; i < log.size() && log.get(i).contains(" pc ") && n < FRAMES; i++) {
            Matcher m = FRAME.matcher(log.get(i));
            if (!m.find()) continue;
            n++;
            long pc = Long.parseLong(m.group(2), 16);
            long offset = m.group(5) == null ? 0 : Long.parseLong(m.group(5), 16);
            sb.append('#').append(m.group(1)).append(' ').append(m.group(4)).append(" pc ")
                    .append(m.group(2)).append(" code from ");
            try (RandomAccessFile f = new RandomAccessFile(m.group(3), "r")) {
                code(f, offset, pc, sb);
            } catch (IOException | RuntimeException e) {
                sb.append("? ").append(e).append('\n');
            }
        }
        return sb.toString();
    }

    private static void code(RandomAccessFile f, long elf, long pc, StringBuilder sb) throws IOException {
        // ELF64: the program headers say where in the file an address is
        long ph = elf + le(f, elf + 32, 8);
        int size = (int) le(f, elf + 54, 2), count = (int) le(f, elf + 56, 2);
        for (int i = 0; i < count; i++) {
            long h = ph + (long) i * size;
            if (le(f, h, 4) != 1 /* PT_LOAD */) continue;
            long off = le(f, h + 8, 8), va = le(f, h + 16, 8), len = le(f, h + 32, 8);
            if (pc < va || pc >= va + len) continue;
            long from = Math.max(va, pc - BEFORE), to = Math.min(va + len, pc + AFTER);
            byte[] b = new byte[(int) (to - from)];
            f.seek(elf + off + from - va);
            f.readFully(b);
            sb.append(Long.toHexString(from)).append('\n');
            for (int j = 0; j < b.length; j++) {
                sb.append(Character.forDigit(b[j] >> 4 & 15, 16)).append(Character.forDigit(b[j] & 15, 16));
                if (j % 64 == 63 || j == b.length - 1) sb.append('\n');
            }
            return;
        }
        sb.append("? not in the file\n");
    }

    private static long le(RandomAccessFile f, long at, int bytes) throws IOException {
        f.seek(at);
        long v = 0;
        for (int i = 0; i < bytes; i++) v |= (long) f.readUnsignedByte() << 8 * i;
        return v;
    }
}
