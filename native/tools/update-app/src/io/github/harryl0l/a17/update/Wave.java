package io.github.harryl0l.a17.update;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.BitmapShader;
import android.graphics.Canvas;
import android.graphics.Matrix;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.Shader;
import android.os.SystemClock;
import android.view.View;

/**
 * Material 3 Expressive's progress: a wave up to where it is, a line for the
 * rest. The wave is one length of it, drawn once, that slides along: stroking
 * a path anew for every frame is a lot of work for a GPU.
 */
final class Wave extends View {
    private final Paint line = new Paint(Paint.ANTI_ALIAS_FLAG), wave = new Paint(Paint.ANTI_ALIAS_FLAG),
            dot = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Matrix at = new Matrix();
    private final BitmapShader tile;
    private final float dp, high;
    private final int length, tall;
    private float shown;
    private int percent = -1;  // -1: not known

    Wave(Context c, int on, int off) {
        super(c);
        dp = getResources().getDisplayMetrics().density;
        high = 3 * dp;
        length = Math.round(40 * dp);
        tall = Math.round(16 * dp);
        line.setStrokeWidth(4 * dp);
        line.setStrokeCap(Paint.Cap.ROUND);
        line.setColor(off);
        dot.setColor(on);
        Bitmap b = Bitmap.createBitmap(length, tall, Bitmap.Config.ARGB_8888);
        Path p = new Path();
        for (int x = -8; x <= length + 8; x++) {
            if (x == -8) p.moveTo(x, tall / 2f + sine(x));
            else p.lineTo(x, tall / 2f + sine(x));
        }
        Paint pen = new Paint(Paint.ANTI_ALIAS_FLAG);
        pen.setStyle(Paint.Style.STROKE);
        pen.setStrokeJoin(Paint.Join.ROUND);
        pen.setStrokeWidth(4 * dp);
        pen.setColor(on);
        new Canvas(b).drawPath(p, pen);
        tile = new BitmapShader(b, Shader.TileMode.REPEAT, Shader.TileMode.CLAMP);
        wave.setShader(tile);
    }

    private float sine(float x) { return (float) Math.sin(x / length * 2 * Math.PI) * high; }

    void set(int percent) {
        if (percent < 0 || this.percent < 0) shown = Math.max(0, percent) / 100f;
        this.percent = percent;
        invalidate();
    }

    @Override
    protected void onDraw(Canvas c) {
        long t = SystemClock.uptimeMillis();
        float l = 2 * dp, r = getWidth() - 2 * dp, w = r - l, gap = 8 * dp, y = getHeight() / 2f;
        float from = l, to;
        if (percent < 0) {
            float p = (t % 1800) / 1800f * 1.4f;
            from = l + w * Math.max(0, p - 0.4f);
            to = l + w * Math.min(1, p);
        } else {
            shown += (percent / 100f - shown) * 0.1f;
            to = l + w * shown;
        }
        if (from - gap > l) c.drawLine(l, y, from - gap, y, line);
        if (to + gap < r) c.drawLine(to + gap, y, r, y, line);
        float move = (t % 1000) / 1000f * length;
        at.setTranslate(move, y - tall / 2f);
        tile.setLocalMatrix(at);
        wave.setShader(tile);
        c.drawRect(from, y - tall / 2f, to, y + tall / 2f, wave);
        c.drawCircle(from, y + sine(from - move), 2 * dp, dot);
        c.drawCircle(to, y + sine(to - move), 2 * dp, dot);
        if (isShown()) postInvalidateOnAnimation();
    }
}
