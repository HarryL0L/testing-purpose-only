package io.github.harryl0l.a17.gallery;

import android.content.Context;
import android.content.res.ColorStateList;
import android.content.res.Configuration;
import android.graphics.Canvas;
import android.graphics.ColorFilter;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.PixelFormat;
import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.RippleDrawable;
import android.view.Gravity;
import android.view.View;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.TextView;

/** Colours (the wallpaper's), icons and shapes. */
final class Ui {
    static final String BACK = "M20 11H7.83l5.59-5.59L12 4l-8 8 8 8 1.41-1.41L7.83 13H20v-2z";
    static final String CLOSE = "M19 6.41L17.59 5 12 10.59 6.41 5 5 6.41 10.59 12 5 17.59 6.41 19 12 13.41"
            + " 17.59 19 19 17.59 13.41 12z";
    static final String SHARE = "M18 16.08c-.76 0-1.44.3-1.96.77L8.91 12.7c.05-.23.09-.46.09-.7s-.04-.47-.09-.7"
            + "l7.05-4.11c.54.5 1.25.81 2.04.81 1.66 0 3-1.34 3-3s-1.34-3-3-3-3 1.34-3 3c0 .24.04.47.09.7L8.04"
            + " 9.81C7.5 9.31 6.79 9 6 9c-1.66 0-3 1.34-3 3s1.34 3 3 3c.79 0 1.5-.31 2.04-.81l7.12 4.16c-.05.21"
            + "-.08.43-.08.65 0 1.61 1.31 2.92 2.92 2.92 1.61 0 2.92-1.31 2.92-2.92s-1.31-2.92-2.92-2.92z";
    static final String DELETE = "M6 19c0 1.1.9 2 2 2h8c1.1 0 2-.9 2-2V7H6v12zM19 4h-3.5l-1-1h-5l-1 1H5v2h14V4z";
    static final String EDIT = "M3 17.25V21h3.75L17.81 9.94l-3.75-3.75L3 17.25zM20.71 7.04c.39-.39.39-1.02 0"
            + "-1.41l-2.34-2.34c-.39-.39-1.02-.39-1.41 0l-1.83 1.83 3.75 3.75 1.83-1.83z";
    static final String MORE = "M12 8c1.1 0 2-.9 2-2s-.9-2-2-2-2 .9-2 2 .9 2 2 2zm0 2c-1.1 0-2 .9-2 2s.9 2 2 2"
            + " 2-.9 2-2-.9-2-2-2zm0 6c-1.1 0-2 .9-2 2s.9 2 2 2 2-.9 2-2-.9-2-2-2z";
    static final String PLAY = "M8 5v14l11-7z";
    static final String PAUSE = "M6 19h4V5H6v14zm8-14v14h4V5h-4z";
    static final String CHECK = "M9 16.17L4.83 12l-1.42 1.41L9 19 21 7l-1.41-1.41z";
    static final String PHOTO = "M21 19V5c0-1.1-.9-2-2-2H5c-1.1 0-2 .9-2 2v14c0 1.1.9 2 2 2h14c1.1 0 2-.9 2-2z"
            + "M8.5 13.5l2.5 3.01L14.5 12l4.5 6H5l3.5-4.5z";
    static final String ALBUMS = "M22 16V4c0-1.1-.9-2-2-2H8c-1.1 0-2 .9-2 2v12c0 1.1.9 2 2 2h12c1.1 0 2-.9 2-2z"
            + "m-11-4l2.03 2.71L16 11l4 5H8l3-4zM2 6v14c0 1.1.9 2 2 2h14v-2H4V6H2z";

    static final String ROTATE = "M15.55 5.55L11 1v3.07C7.06 4.56 4 7.92 4 12s3.05 7.44 7 7.93v-2.02c-2.84-.48-5"
            + "-2.94-5-5.91s2.16-5.43 5-5.91V10l4.55-4.45zM19.93 11c-.17-1.39-.72-2.73-1.62-3.89l-1.42 1.42c.54.75"
            + ".88 1.6 1.02 2.47h2.02zM13 17.9v2.02c1.39-.17 2.74-.71 3.9-1.61l-1.44-1.44c-.75.54-1.59.89-2.46 1.03z"
            + "m3.89-2.42l1.42 1.41c.9-1.16 1.45-2.5 1.62-3.89h-2.02c-.14.87-.48 1.72-1.02 2.48z";
    static final String FLIP = "M15 21h2v-2h-2v2zm4-12h2V7h-2v2zM3 5v14c0 1.1.9 2 2 2h4v-2H5V5h4V3H5c-1.1 0-2 .9-2 2z"
            + "m16-2v2h2c0-1.1-.9-2-2-2zm-8 20h2V1h-2v22zm8-6h2v-2h-2v2zM15 5h2V3h-2v2zm4 8h2v-2h-2v2zm0 8c1.1 0 2"
            + "-.9 2-2h-2v2z";

    final Context c;
    final boolean dark;
    final int surface, low, high, text, faint, primary, onPrimary, container, onContainer;
    private final float dp;

    Ui(Context c, boolean alwaysDark) {
        this.c = c;
        dp = c.getResources().getDisplayMetrics().density;
        dark = alwaysDark || (c.getResources().getConfiguration().uiMode & Configuration.UI_MODE_NIGHT_MASK)
                == Configuration.UI_MODE_NIGHT_YES;
        surface = pick(android.R.color.system_surface_light, android.R.color.system_surface_dark);
        low = pick(android.R.color.system_surface_container_light, android.R.color.system_surface_container_dark);
        high = pick(android.R.color.system_surface_container_high_light,
                android.R.color.system_surface_container_high_dark);
        text = pick(android.R.color.system_on_surface_light, android.R.color.system_on_surface_dark);
        faint = pick(android.R.color.system_on_surface_variant_light,
                android.R.color.system_on_surface_variant_dark);
        primary = pick(android.R.color.system_primary_light, android.R.color.system_primary_dark);
        onPrimary = pick(android.R.color.system_on_primary_light, android.R.color.system_on_primary_dark);
        container = pick(android.R.color.system_primary_container_light,
                android.R.color.system_primary_container_dark);
        onContainer = pick(android.R.color.system_on_primary_container_light,
                android.R.color.system_on_primary_container_dark);
    }

    private int pick(int light, int night) { return c.getColor(dark ? night : light); }

    int dp(float v) { return Math.round(v * dp); }

    static int alpha(int color, int a) { return color & 0xffffff | a << 24; }

    TextView label(String s, float sp, int weight, int color) {
        TextView t = new TextView(c);
        t.setText(s);
        t.setTextSize(sp);
        t.setTextColor(color);
        t.setTypeface(Typeface.create(Typeface.DEFAULT, weight, false));
        return t;
    }

    /** A rounded shape that ripples when touched; radius under 0: a pill. */
    Drawable shape(int color, float radius, int ripple) {
        GradientDrawable g = new GradientDrawable(), m = new GradientDrawable();
        float r = radius < 0 ? dp(200) : dp(radius);
        g.setColor(color);
        g.setCornerRadius(r);
        m.setColor(-1);
        m.setCornerRadius(r);
        return ripple == 0 ? g : new RippleDrawable(ColorStateList.valueOf(alpha(ripple, 40)), g, m);
    }

    ImageView button(String icon, String name, int color, int background, View.OnClickListener l) {
        ImageView b = new ImageView(c);
        b.setImageDrawable(new Icon(icon, color, dp(24)));
        b.setScaleType(ImageView.ScaleType.CENTER);
        b.setBackground(shape(background, -1, color));
        b.setContentDescription(name);
        b.setTooltipText(name);
        b.setOnClickListener(l);
        b.setLayoutParams(new LinearLayout.LayoutParams(dp(52), dp(48)));
        return b;
    }

    /** Material's floating toolbar. */
    LinearLayout toolbar(int color) {
        LinearLayout bar = new LinearLayout(c);
        bar.setGravity(Gravity.CENTER_VERTICAL);
        bar.setPadding(dp(8), dp(8), dp(8), dp(8));
        bar.setBackground(shape(color, -1, 0));
        bar.setElevation(dp(6));
        bar.setClickable(true);
        return bar;
    }

    static final class Icon extends Drawable {
        private final Path path;
        private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final int size;

        Icon(String data, int color, int size) {
            path = parse(data);
            paint.setColor(color);
            this.size = size;
        }
        @Override public void draw(Canvas v) {
            v.save();
            v.translate(getBounds().left, getBounds().top);
            v.scale(getBounds().width() / 24f, getBounds().height() / 24f);
            v.drawPath(path, paint);
            v.restore();
        }
        @Override public int getIntrinsicWidth() { return size; }
        @Override public int getIntrinsicHeight() { return size; }
        @Override public void setAlpha(int a) { paint.setAlpha(a); }
        @Override public void setColorFilter(ColorFilter f) { paint.setColorFilter(f); }
        @Override public int getOpacity() { return PixelFormat.TRANSLUCENT; }
    }

    // The part of SVG's path syntax the icons above use
    private static Path parse(String d) {
        Path p = new Path();
        p.setFillType(Path.FillType.EVEN_ODD);
        java.util.regex.Matcher m = java.util.regex.Pattern
                .compile("[a-zA-Z]|-?(?:\\d+\\.?\\d*|\\.\\d+)").matcher(d);
        java.util.List<String> t = new java.util.ArrayList<>();
        while (m.find()) t.add(m.group());
        float x = 0, y = 0, sx = 0, sy = 0, cx = 0, cy = 0;
        char op = 0;
        for (int i = 0; i < t.size(); ) {
            if (Character.isLetter(t.get(i).charAt(0))) op = t.get(i++).charAt(0);
            char u = Character.toUpperCase(op);
            float ox = op == u ? 0 : x, oy = op == u ? 0 : y;
            int n = u == 'Z' ? 0 : u == 'H' || u == 'V' ? 1 : u == 'C' ? 6 : u == 'S' ? 4 : 2;
            float[] a = new float[n];
            for (int k = 0; k < n; k++) a[k] = Float.parseFloat(t.get(i++));
            float px = x, py = y;
            switch (u) {
                case 'M': p.moveTo(x = sx = ox + a[0], y = sy = oy + a[1]); op = op == u ? 'L' : 'l'; break;
                case 'L': p.lineTo(x = ox + a[0], y = oy + a[1]); break;
                case 'H': p.lineTo(x = ox + a[0], y); break;
                case 'V': p.lineTo(x, y = oy + a[0]); break;
                case 'C':
                    p.cubicTo(ox + a[0], oy + a[1], cx = ox + a[2], cy = oy + a[3], x = ox + a[4], y = oy + a[5]);
                    continue;
                case 'S':
                    p.cubicTo(2 * px - cx, 2 * py - cy, cx = ox + a[0], cy = oy + a[1], x = ox + a[2], y = oy + a[3]);
                    continue;
                default: p.close(); x = sx; y = sy;
            }
            cx = x;
            cy = y;
        }
        return p;
    }
}
