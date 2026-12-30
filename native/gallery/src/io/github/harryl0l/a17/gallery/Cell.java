package io.github.harryl0l.a17.gallery;

import android.animation.ValueAnimator;
import android.graphics.Bitmap;
import android.graphics.BitmapShader;
import android.graphics.Canvas;
import android.graphics.Matrix;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.Shader;
import android.graphics.Typeface;
import android.view.View;

/** One tile of the grid. */
final class Cell extends View implements Thumbs.Target {
    private final Ui ui;
    private final Thumbs thumbs;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.FILTER_BITMAP_FLAG);
    private final Paint over = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Path clip = new Path();
    private final float[] corners = new float[8];
    private final Matrix matrix = new Matrix();
    private Bitmap bitmap;
    private BitmapShader shader;
    private Object job;
    private float shrink;  // 0..1: how selected it looks
    private ValueAnimator anim;
    private boolean selecting;
    boolean chosen;
    Item item;

    Cell(Ui ui, Thumbs thumbs) {
        super(ui.c);
        this.ui = ui;
        this.thumbs = thumbs;
        over.setTextSize(ui.dp(12));
        over.setTypeface(Typeface.create(Typeface.DEFAULT, 600, false));
    }

    /** Corner radii clockwise from the top left, in pixels. */
    void set(Item i, float tl, float tr, float br, float bl) {
        float[] r = {tl, tl, tr, tr, br, br, bl, bl};
        System.arraycopy(r, 0, corners, 0, 8);
        setVisibility(i == null ? INVISIBLE : VISIBLE);
        if (i != item) {
            clear();
            item = i;
            chosen = false;
            shrink = 0;
            if (anim != null) anim.cancel();
            if (i != null) setContentDescription((i.video ? "Video, " : "Photo, ")
                    + android.text.format.DateUtils.formatDateTime(getContext(), i.time,
                    android.text.format.DateUtils.FORMAT_SHOW_DATE | android.text.format.DateUtils.FORMAT_SHOW_TIME));
        }
        request();
        invalidate();
    }

    private void clear() {
        if (job != null) thumbs.cancel(job);
        job = null;
        bitmap = null;
        shader = null;
    }

    private void request() {
        if (item == null || getWidth() == 0 || job != null || bitmap != null) return;
        int size = Thumbs.bucket(getWidth());
        Bitmap b = thumbs.cached(item, size);
        if (b != null) show(b);
        else job = thumbs.load(item, size, this);
    }

    @Override public void onThumb(Item i, Bitmap b) {
        if (i != item) return;
        job = null;
        show(b);
    }

    private void show(Bitmap b) {
        bitmap = b;
        shader = new BitmapShader(b, Shader.TileMode.CLAMP, Shader.TileMode.CLAMP);
        invalidate();
    }

    void choose(boolean mode, boolean on, boolean animate) {
        if (mode != selecting) {
            selecting = mode;
            invalidate();
        }
        if (on == chosen) return;
        chosen = on;
        setSelected(on);
        if (anim != null) anim.cancel();
        if (!animate) {
            shrink = on ? 1 : 0;
            invalidate();
            return;
        }
        anim = ValueAnimator.ofFloat(shrink, on ? 1 : 0).setDuration(250);
        anim.setInterpolator(new android.view.animation.OvershootInterpolator());
        anim.addUpdateListener(a -> {
            shrink = (float) a.getAnimatedValue();
            invalidate();
        });
        anim.start();
    }

    @Override protected void onMeasure(int w, int h) {
        int s = MeasureSpec.getSize(w);
        setMeasuredDimension(s, s);
    }

    @Override protected void onSizeChanged(int w, int h, int ow, int oh) {
        if (item != null && Thumbs.bucket(w) != Thumbs.bucket(ow)) clear();
        request();
    }

    @Override protected void onDraw(Canvas v) {
        float w = getWidth(), in = Math.max(0, shrink) * w * .09f;
        if (shrink > 0) {
            over.setColor(ui.container);
            round(v, 0, w, 0, over);
        }
        if (shader != null) {
            float s = Math.max((w - 2 * in) / bitmap.getWidth(), (w - 2 * in) / bitmap.getHeight());
            matrix.setScale(s, s);
            matrix.postTranslate((w - bitmap.getWidth() * s) / 2, (w - bitmap.getHeight() * s) / 2);
            shader.setLocalMatrix(matrix);
            paint.setShader(shader);
        } else {
            paint.setShader(null);
            paint.setColor(ui.low);
        }
        round(v, in, w - in, Math.max(0, shrink) * ui.dp(18), paint);
        if (item != null && item.video) {
            String t = Item.clock(item.duration);
            float tw = over.measureText(t), pad = ui.dp(6), h = ui.dp(20);
            float r = w - in - pad, b = w - in - pad, l = r - tw - ui.dp(24);
            over.setColor(0x99000000);
            v.drawRoundRect(l, b - h, r, b, h / 2, h / 2, over);
            over.setColor(-1);
            v.drawText(t, r - tw - ui.dp(7), b - ui.dp(5.5f), over);
            clip.reset();
            clip.moveTo(l + ui.dp(7), b - h + ui.dp(6));
            clip.lineTo(l + ui.dp(7), b - ui.dp(6));
            clip.lineTo(l + ui.dp(14), b - h / 2);
            clip.close();
            v.drawPath(clip, over);
        }
        if (selecting) {
            float r = ui.dp(11), cx = ui.dp(17), cy = ui.dp(17);
            if (chosen) {
                over.setColor(ui.primary);
                v.drawCircle(cx, cy, r, over);
                Ui.Icon i = new Ui.Icon(Ui.CHECK, ui.onPrimary, 0);
                int k = ui.dp(8);
                i.setBounds((int) cx - k, (int) cy - k, (int) cx + k, (int) cy + k);
                i.draw(v);
            } else {
                over.setColor(0x55000000);
                v.drawCircle(cx, cy, r, over);
                over.setColor(-1);
                over.setStyle(Paint.Style.STROKE);
                over.setStrokeWidth(ui.dp(2));
                v.drawCircle(cx, cy, r - ui.dp(1), over);
                over.setStyle(Paint.Style.FILL);
            }
        }
        if (isPressed()) {
            over.setColor(Ui.alpha(ui.text, 40));
            round(v, in, w - in, 0, over);
        }
    }

    @Override protected void drawableStateChanged() {
        super.drawableStateChanged();
        invalidate();
    }

    private void round(Canvas v, float a, float b, float min, Paint p) {
        float[] r = corners;
        if (min > 0) {
            r = new float[8];
            for (int i = 0; i < 8; i++) r[i] = Math.max(corners[i], min);
        }
        clip.reset();
        clip.addRoundRect(a, a, b, b, r, Path.Direction.CW);
        v.drawPath(clip, p);
    }
}
