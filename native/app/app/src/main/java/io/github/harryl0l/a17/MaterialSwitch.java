package io.github.harryl0l.a17;

import android.animation.ValueAnimator;
import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.view.MotionEvent;
import android.view.animation.PathInterpolator;
import android.widget.Switch;

/** Material 3's switch, drawn here: the app has no Material library. Its row takes the taps. */
final class MaterialSwitch extends Switch {
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Path check = new Path();
    private final float dp;
    private final int accent, onAccent, track, outline;
    private ValueAnimator move;
    private float at;  // 0 off, 1 on

    MaterialSwitch(Context c, int accent, int onAccent, int track, int outline) {
        super(c);
        dp = getResources().getDisplayMetrics().density;
        this.accent = accent;
        this.onAccent = onAccent;
        this.track = track;
        this.outline = outline;
        setClickable(false);
        setFocusable(false);
        setBackground(null);
    }

    @Override
    public void setChecked(boolean on) {
        super.setChecked(on);
        float to = on ? 1 : 0;
        if (move != null) move.cancel();
        if (!isLaidOut()) {
            at = to;
            return;
        }
        move = ValueAnimator.ofFloat(at, to).setDuration(250);
        move.setInterpolator(new PathInterpolator(0.2f, 0, 0, 1));
        move.addUpdateListener(a -> {
            at = (float) a.getAnimatedValue();
            invalidate();
        });
        move.start();
    }

    @Override
    public boolean onTouchEvent(MotionEvent e) {
        return false;
    }

    @Override
    public void onMeasure(int w, int h) {
        setMeasuredDimension(Math.round(52 * dp), Math.round(32 * dp));
    }

    @Override
    protected void onDraw(Canvas c) {
        float w = 52 * dp, h = 32 * dp;
        paint.setStyle(Paint.Style.FILL);
        paint.setColor(mix(track, accent));
        c.drawRoundRect(0, 0, w, h, h / 2, h / 2, paint);
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(2 * dp);
        paint.setColor(mix(outline, accent));
        c.drawRoundRect(dp, dp, w - dp, h - dp, h / 2 - dp, h / 2 - dp, paint);
        float x = (getLayoutDirection() == LAYOUT_DIRECTION_RTL ? 36 - 20 * at : 16 + 20 * at) * dp;
        paint.setStyle(Paint.Style.FILL);
        paint.setColor(mix(outline, onAccent));
        c.drawCircle(x, h / 2, (8 + 4 * at) * dp, paint);
        if (at < 0.5f) return;
        check.rewind();
        check.moveTo(x - 4.5f * dp, h / 2 + 0.3f * dp);
        check.lineTo(x - 1.4f * dp, h / 2 + 3.4f * dp);
        check.lineTo(x + 4.8f * dp, h / 2 - 3.2f * dp);
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(1.8f * dp);
        paint.setColor(accent);
        paint.setAlpha(Math.round(255 * (2 * at - 1)));
        c.drawPath(check, paint);
    }

    private int mix(int a, int b) {
        int out = 0;
        for (int s = 0; s < 32; s += 8) {
            int p = a >>> s & 255, q = b >>> s & 255;
            out |= Math.round(p + (q - p) * at) << s;
        }
        return out;
    }
}
