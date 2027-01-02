import android.graphics.ImageFormat;
import android.graphics.Rect;
import android.media.Image;
import android.media.ImageReader;
import android.media.MediaCodec;
import android.media.MediaCodecInfo;
import android.media.MediaCodecList;
import android.media.MediaExtractor;
import android.media.MediaFormat;
import java.nio.ByteBuffer;
import java.util.TreeMap;
import java.util.zip.CRC32;

/**
 * Whether two of a device's decoders give the same pictures of a video:
 *   CLASSPATH=videocheck.jar app_process /system/bin VideoCheck FILE [NAME...]
 * For each decoder (default: all that take it) every picture's checksum by its
 * time, then with a flush and a seek in the middle, then into a surface; "list"
 * as FILE prints what the decoders say they can do.
 */
public final class VideoCheck {
    static String file;

    public static void main(String[] a) throws Exception {
        MediaCodecInfo[] all = new MediaCodecList(MediaCodecList.ALL_CODECS).getCodecInfos();
        if (a[0].equals("list")) {
            for (MediaCodecInfo c : all) if (!c.isEncoder()) about(c);
            System.out.flush();
            System.exit(0);
        }
        file = a[0];
        MediaFormat f = track(new MediaExtractor());
        String mime = f.getString(MediaFormat.KEY_MIME);
        System.out.println(mime + " chosen first: " + new MediaCodecList(MediaCodecList.REGULAR_CODECS).findDecoderForFormat(f));
        java.util.List<String> names = new java.util.ArrayList<>();
        for (int i = 1; i < a.length; i++) names.add(a[i]);
        if (names.isEmpty())
            for (MediaCodecInfo c : all)
                if (!c.isEncoder() && !c.isAlias() && java.util.Arrays.asList(c.getSupportedTypes()).contains(mime))
                    names.add(c.getName());
        TreeMap<Long, Long> first = null;
        int wrong = 0;
        for (String n : names)
            for (String how : new String[] {"bytes", "seek", "surface"}) {
                long t0 = System.nanoTime();
                TreeMap<Long, Long> got;
                try {
                    got = decode(n, how);
                } catch (Exception e) {
                    System.out.println("WRONG " + n + " " + how + ": " + e);
                    wrong++;
                    continue;
                }
                long ms = (System.nanoTime() - t0) / 1000000;
                if (first == null) first = got;
                boolean same = got.equals(first);
                if (!same) wrong++;
                System.out.println((same ? "ok    " : "WRONG ") + n + " " + how + ": " + got.size()
                        + " pictures, " + Long.toHexString(got.hashCode() & 0xffffffffL) + ", " + ms + " ms");
                if (!same) {
                    int shown = 0;
                    for (Long t : first.keySet())
                        if (!first.get(t).equals(got.get(t)) && shown++ < 5)
                            System.out.println("      at " + t + ": " + got.get(t) + ", not " + first.get(t));
                }
            }
        System.out.println(wrong + " wrong");
        System.exit(wrong == 0 ? 0 : 1);
    }

    static MediaFormat track(MediaExtractor x) throws Exception {
        x.setDataSource(file);
        for (int i = 0; i < x.getTrackCount(); i++)
            if (x.getTrackFormat(i).getString(MediaFormat.KEY_MIME).startsWith("video/")) {
                x.selectTrack(i);
                return x.getTrackFormat(i);
            }
        throw new Exception("no video in " + file);
    }

    static TreeMap<Long, Long> decode(String name, String how) throws Exception {
        MediaExtractor x = new MediaExtractor();
        MediaFormat f = track(x);
        ImageReader r = null;
        MediaCodec c = MediaCodec.createByCodecName(name);
        if (how.equals("surface"))
            r = ImageReader.newInstance(f.getInteger(MediaFormat.KEY_WIDTH), f.getInteger(MediaFormat.KEY_HEIGHT),
                    ImageFormat.YUV_420_888, 3);
        else
            f.setInteger(MediaFormat.KEY_COLOR_FORMAT, MediaCodecInfo.CodecCapabilities.COLOR_FormatYUV420Flexible);
        c.configure(f, r == null ? null : r.getSurface(), null, 0);
        c.start();
        TreeMap<Long, Long> out = new TreeMap<>();
        MediaCodec.BufferInfo b = new MediaCodec.BufferInfo();
        boolean in = true;
        int given = 0;
        long last = System.nanoTime();
        while (true) {
            if (how.equals("seek") && given == 40) {  // all of it again, from the start
                given++;
                c.flush();
                x.seekTo(0, MediaExtractor.SEEK_TO_CLOSEST_SYNC);
                out.clear();
                in = true;
            }
            int i = in ? c.dequeueInputBuffer(2000) : -1;
            if (i >= 0) {
                int n = x.readSampleData(c.getInputBuffer(i), 0);
                if (n < 0) {
                    c.queueInputBuffer(i, 0, 0, 0, MediaCodec.BUFFER_FLAG_END_OF_STREAM);
                    in = false;
                } else {
                    c.queueInputBuffer(i, 0, n, x.getSampleTime(), 0);
                    x.advance();
                    given++;
                }
                last = System.nanoTime();
            }
            int o = c.dequeueOutputBuffer(b, 2000);
            if (o >= 0) {
                last = System.nanoTime();
                if (b.size > 0) {
                    if (r == null) {
                        try (Image im = c.getOutputImage(o)) {
                            out.put(b.presentationTimeUs, sum(im));
                        }
                        c.releaseOutputBuffer(o, false);
                    } else {
                        c.releaseOutputBuffer(o, b.presentationTimeUs * 1000);
                        Image im = null;
                        for (int t = 0; t < 2000 && (im = r.acquireNextImage()) == null; t++) Thread.sleep(2);
                        if (im == null) throw new Exception("no picture on the surface");
                        out.put(im.getTimestamp() / 1000, sum(im));
                        im.close();
                    }
                } else {
                    c.releaseOutputBuffer(o, false);
                }
                if ((b.flags & MediaCodec.BUFFER_FLAG_END_OF_STREAM) != 0) break;
            }
            if (System.nanoTime() - last > 60e9) throw new Exception("stuck after " + given + " in, " + out.size() + " out");
        }
        c.stop();
        c.release();
        if (r != null) r.close();
        x.release();
        return out;
    }

    static long sum(Image im) {
        CRC32 crc = new CRC32();
        Rect crop = im.getCropRect();
        int w = crop.width(), h = crop.height();
        crc.update(w); crc.update(h);
        Image.Plane[] ps = im.getPlanes();
        for (int p = 0; p < 3; p++) {
            int pw = p == 0 ? w : (w + 1) / 2, ph = p == 0 ? h : (h + 1) / 2, d = p == 0 ? 1 : 2;
            ByteBuffer b = ps[p].getBuffer();
            int step = ps[p].getPixelStride(), stride = ps[p].getRowStride();
            byte[] line = new byte[(pw - 1) * step + 1], row = new byte[pw];
            for (int y = 0; y < ph; y++) {
                b.position((crop.top / d + y) * stride + crop.left / d * step);
                b.get(line);
                for (int q = 0; q < pw; q++) row[q] = line[q * step];
                crc.update(row);
            }
        }
        return crc.getValue();
    }

    static void about(MediaCodecInfo c) {
        for (String t : c.getSupportedTypes()) {
            if (!t.startsWith("video/")) continue;
            MediaCodecInfo.CodecCapabilities k = c.getCapabilitiesForType(t);
            MediaCodecInfo.VideoCapabilities v = k.getVideoCapabilities();
            StringBuilder s = new StringBuilder(c.getName() + " " + t + (c.isHardwareAccelerated() ? " hardware" : " software")
                    + (c.isVendor() ? " vendor" : "") + " " + v.getSupportedWidths() + "x" + v.getSupportedHeights()
                    + " bitrate " + v.getBitrateRange() + " instances " + k.getMaxSupportedInstances()
                    + " points " + v.getSupportedPerformancePoints() + " adaptive "
                    + k.isFeatureSupported(MediaCodecInfo.CodecCapabilities.FEATURE_AdaptivePlayback) + " levels");
            for (MediaCodecInfo.CodecProfileLevel p : k.profileLevels)
                s.append(" ").append(Integer.toHexString(p.profile)).append(":").append(Integer.toHexString(p.level));
            for (int[] wh : new int[][] {{1920, 1080, 60}, {3840, 2160, 60}})
                s.append(" ").append(wh[0]).append("@").append(wh[2]).append("=").append(
                        v.areSizeAndRateSupported(wh[0], wh[1], wh[2]));
            System.out.println(s);
        }
    }
}
