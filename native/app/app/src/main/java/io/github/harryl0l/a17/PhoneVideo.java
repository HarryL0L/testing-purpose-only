package io.github.harryl0l.a17;

import android.content.Context;
import android.media.MediaCodecInfo;
import android.media.MediaCodecInfo.CodecCapabilities;
import android.media.MediaCodecInfo.VideoCapabilities;
import android.media.MediaCodecList;
import android.util.Log;
import android.util.Range;
import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.util.Arrays;
import java.util.List;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/**
 * The phone's video decoders for Android 17 (native/nvideo): before each start,
 * what this phone's own list says of them, for Android 17's codec service
 * (c2phone.conf) and its codec list (media_codecs_c2.xml).
 */
final class PhoneVideo {
    private static final String CONF = "root/vendor/etc/c2phone.conf";
    private static final String XML = "root/vendor/etc/media_codecs_c2.xml";
    private static final String MANIFEST = "root/vendor/etc/vintf/manifest/native-video.xml";

    private static final class Kind {
        final String mime, name;
        final int delay;  // pictures a decoder may hold back
        final List<Integer> profiles;  // the 8-bit ones
        Kind(String mime, String name, int delay, Integer... profiles) {
            this.mime = mime; this.name = name; this.delay = delay; this.profiles = Arrays.asList(profiles);
        }
    }
    private static final Kind[] KINDS = {
        new Kind("video/avc", "avc", 20, MediaCodecInfo.CodecProfileLevel.AVCProfileBaseline,
                MediaCodecInfo.CodecProfileLevel.AVCProfileMain, MediaCodecInfo.CodecProfileLevel.AVCProfileHigh,
                MediaCodecInfo.CodecProfileLevel.AVCProfileConstrainedBaseline,
                MediaCodecInfo.CodecProfileLevel.AVCProfileConstrainedHigh),
        new Kind("video/hevc", "hevc", 20, MediaCodecInfo.CodecProfileLevel.HEVCProfileMain),
        new Kind("video/x-vnd.on2.vp9", "vp9", 12, MediaCodecInfo.CodecProfileLevel.VP9Profile0),
        new Kind("video/av01", "av1", 12, MediaCodecInfo.CodecProfileLevel.AV1ProfileMain8),
    };

    /** What Android 17 was given at its last start, for the log. */
    static volatile String status = "not started yet";

    /** The switch: on unless switched off. */
    static boolean on(Context c) {
        return c.getSharedPreferences("display", Context.MODE_PRIVATE).getBoolean("phone_video", true);
    }

    static void install(Context c, String dir) {
        StringBuilder conf = new StringBuilder(), said = new StringBuilder();
        StringBuilder xml = new StringBuilder();
        if (on(c)) {
            try {
                describe(conf, xml, said, true);
            } catch (RuntimeException e) {
                Log.e("a17", "the phone's codecs", e);
                conf.setLength(0);
            }
        }
        // Android 17 waits for a codec service it was told of: the three go together
        boolean any = conf.length() > 0;
        try {
            if (any) {
                write(new File(dir, CONF), conf.toString());
                write(new File(dir, XML), xml.toString());
                try (java.io.InputStream in = c.getAssets().open("native-video.xml")) {
                    write(new File(dir, MANIFEST), in);
                }
            }
        } catch (IOException e) {
            Log.e("a17", "the phone's video decoders", e);
            any = false;
            said.append(" (").append(e).append(')');
        }
        if (!any) for (String f : new String[] {MANIFEST, CONF, XML}) new File(dir, f).delete();
        status = !on(c) ? "switched off" : said.length() > 0 ? said.toString() : "the phone lists none";
    }

    /** The phone's list in Android 17's words (the test, native/nvideo/test, takes any decoder). */
    static void describe(StringBuilder conf, StringBuilder xml, StringBuilder said, boolean hardware) {
        xml.append("<MediaCodecs>\n    <Decoders>\n");
        MediaCodecInfo[] all = new MediaCodecList(MediaCodecList.REGULAR_CODECS).getCodecInfos();
        for (Kind k : KINDS)
            for (MediaCodecInfo i : all)
                if ((!hardware || hardware(i)) && add(k, i, conf, xml, said)) break;
        xml.append("    </Decoders>\n</MediaCodecs>\n");
    }

    /** One decoder, if any app may use it. */
    private static boolean add(Kind k, MediaCodecInfo i, StringBuilder conf, StringBuilder xml, StringBuilder said) {
        if (i.isEncoder() || !Arrays.asList(i.getSupportedTypes()).contains(k.mime)) return false;
        String name = i.getName();
        if (name.endsWith(".secure") || name.contains(" ")) return false;
        CodecCapabilities caps = i.getCapabilitiesForType(k.mime);
        VideoCapabilities v = caps.getVideoCapabilities();
        if (v == null || caps.isFeatureRequired(CodecCapabilities.FEATURE_SecurePlayback)
                || caps.isFeatureRequired(CodecCapabilities.FEATURE_TunneledPlayback)) return false;
        StringBuilder profiles = new StringBuilder();
        for (MediaCodecInfo.CodecProfileLevel p : caps.profileLevels)
            if (k.profiles.contains(p.profile))
                profiles.append(profiles.length() > 0 ? "," : "").append(p.profile).append(':').append(p.level);
        if (profiles.length() == 0) return false;

        int w = v.getSupportedWidths().getUpper(), h = v.getSupportedHeightsFor(w).getUpper();
        // The other way up too: a phone's own list then has its widths go as far as its heights
        boolean turned = v.getSupportedHeights().getUpper() > h && v.isSizeSupported(h, w);
        int low = Math.max(v.getSupportedWidths().getLower(), v.getSupportedHeights().getLower());
        long blocks = (long) ((w + 15) / 16) * ((h + 15) / 16);
        long rate = 30;
        try {
            rate = Math.max(1, v.getSupportedFrameRatesFor(w, h).getUpper().longValue());
        } catch (IllegalArgumentException e) {
            Log.w("a17", name + " at " + w + "x" + h, e);
        }
        Range<Integer> bits = v.getBitrateRange();
        String as = "c2.phone." + k.name + ".decoder";
        conf.append(as).append(' ').append(name).append(' ').append(k.mime).append(' ').append(w).append(' ')
                .append(h).append(' ').append(k.delay).append(' ').append(profiles).append('\n');
        xml.append("        <MediaCodec name=\"").append(as).append("\" type=\"").append(k.mime).append("\">\n");
        limit(xml, "size", "min=\"" + low + "x" + low + "\" max=\"" + w + "x" + h + "\"");
        limit(xml, "alignment", "value=\"" + v.getWidthAlignment() + "x" + v.getHeightAlignment() + "\"");
        limit(xml, "block-size", "value=\"16x16\"");
        limit(xml, "block-count", "range=\"1-" + blocks + "\"");
        limit(xml, "blocks-per-second", "range=\"1-" + blocks * rate + "\"");
        limit(xml, "bitrate", "range=\"" + Math.max(1, bits.getLower()) + "-" + bits.getUpper() + "\"");
        limit(xml, "concurrent-instances", "max=\"" + Math.max(1, Math.min(32, caps.getMaxSupportedInstances())) + "\"");
        // What the phone's maker promises: "PerformancePoint(3840x2160@60)"
        List<VideoCapabilities.PerformancePoint> points = v.getSupportedPerformancePoints();
        if (points != null)
            for (VideoCapabilities.PerformancePoint p : points) {
                Matcher m = Pattern.compile("(\\d+)x(\\d+)@(\\d+)").matcher(p.toString());
                if (m.find())
                    limit(xml, "performance-point-" + m.group(1) + "x" + m.group(2),
                            "range=\"" + m.group(3) + "-" + m.group(3) + "\"");
            }
        if (caps.isFeatureSupported(CodecCapabilities.FEATURE_AdaptivePlayback))
            xml.append("            <Feature name=\"adaptive-playback\" />\n");
        if (turned) xml.append("            <Feature name=\"can-swap-width-height\" />\n");
        xml.append("        </MediaCodec>\n");
        said.append(said.length() > 0 ? ", " : "").append(k.name).append(" (").append(name).append(", ")
                .append(w).append('x').append(h).append(" at ").append(rate).append(')');
        return true;
    }

    private static boolean hardware(MediaCodecInfo i) {
        return i.isHardwareAccelerated() && !i.isSoftwareOnly();
    }

    private static void limit(StringBuilder xml, String name, String what) {
        xml.append("            <Limit name=\"").append(name).append("\" ").append(what).append(" />\n");
    }

    private static void write(File f, String s) throws IOException {
        write(f, new java.io.ByteArrayInputStream(s.getBytes(StandardCharsets.UTF_8)));
    }

    private static void write(File f, java.io.InputStream in) throws IOException {
        File t = new File(f.getPath() + ".new");
        Files.copy(in, t.toPath(), StandardCopyOption.REPLACE_EXISTING);
        t.setReadable(true, false);
        Files.move(t.toPath(), f.toPath(), StandardCopyOption.REPLACE_EXISTING);
    }

    private PhoneVideo() {}
}
