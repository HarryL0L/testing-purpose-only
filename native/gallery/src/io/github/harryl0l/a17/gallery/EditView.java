package io.github.harryl0l.a17.gallery;

import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.ColorMatrixColorFilter;
import android.graphics.Paint;
import android.graphics.RectF;
import android.view.MotionEvent;
import android.view.View;

/** The photo as edited; with cropping on, all of it and the crop's frame. */
final class EditView extends View {
    private static final int LEFT = 1, TOP = 2, RIGHT = 4, BOTTOM = 8, MOVE = 16;

    private final Ui ui;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.FILTER_BITMAP_FLAG);
    private final Paint line = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final RectF photo = new RectF(), frame = new RectF();  // where they are on screen
    Bitmap bitmap;
    Edit edit;
    float ratio;  // the crop's, or 0: any
    private boolean cropping;
    private int grab;
    private float lastX, lastY;

    EditView(Ui ui) {
        super(ui.c);
        this.ui = ui;
        line.setColor(-1);
    }

    void setCropping(boolean on) {
        cropping = on;
        invalidate();
    }

    void refresh() {
        if (edit != null) paint.setColorFilter(new ColorMatrixColorFilter(edit.colors()));
        invalidate();
    }

    private void place() {
        RectF c = edit.crop;
        float w = edit.turnedWidth(), h = edit.turnedHeight(), pad = cropping ? ui.dp(24) : 0;
        if (!cropping) {
            w *= c.width();
            h *= c.height();
        }
        float s = Math.min((getWidth() - 2 * pad) / w, (getHeight() - 2 * pad) / h);
        float l = (getWidth() - w * s) / 2, t = (getHeight() - h * s) / 2;
        frame.set(l, t, l + w * s, t + h * s);
        if (cropping) {
            photo.set(frame);
            frame.set(l + c.left * w * s, t + c.top * h * s, l + c.right * w * s, t + c.bottom * h * s);
        } else {
            float pw = w * s / c.width(), ph = h * s / c.height();
            photo.set(l - c.left * pw, t - c.top * ph, l - c.left * pw + pw, t - c.top * ph + ph);
        }
    }

    @Override protected void onDraw(Canvas v) {
        if (bitmap == null || edit == null || getWidth() == 0) return;
        place();
        v.save();
        v.clipRect(cropping ? photo : frame);
        v.drawBitmap(bitmap, edit.matrix(bitmap.getWidth(), bitmap.getHeight(), photo), paint);
        v.restore();
        if (!cropping) return;
        v.save();
        v.clipOutRect(frame);
        v.drawColor(0xa0000000);
        v.restore();
        line.setStrokeCap(Paint.Cap.BUTT);
        line.setStrokeWidth(ui.dp(1));
        line.setStyle(Paint.Style.STROKE);
        v.drawRect(frame, line);
        if (grab != 0) {
            line.setAlpha(120);
            for (int i = 1; i < 3; i++) {
                float x = frame.left + frame.width() * i / 3, y = frame.top + frame.height() * i / 3;
                v.drawLine(x, frame.top, x, frame.bottom, line);
                v.drawLine(frame.left, y, frame.right, y, line);
            }
            line.setAlpha(255);
        }
        line.setStrokeWidth(ui.dp(4));
        line.setStrokeCap(Paint.Cap.ROUND);
        float n = Math.min(ui.dp(20), Math.min(frame.width(), frame.height()) / 3);
        for (int i = 0; i < 4; i++) {
            float x = i % 2 == 0 ? frame.left : frame.right, y = i < 2 ? frame.top : frame.bottom;
            v.drawLine(x, y, x + (i % 2 == 0 ? n : -n), y, line);
            v.drawLine(x, y, x, y + (i < 2 ? n : -n), line);
        }
    }

    @Override public boolean onTouchEvent(MotionEvent e) {
        if (!cropping || edit == null || bitmap == null) return false;
        float x = e.getX(), y = e.getY();
        switch (e.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                place();
                grab = at(x, y);
                if (grab == 0) return false;
                break;
            case MotionEvent.ACTION_MOVE:
                drag((x - lastX) / photo.width(), (y - lastY) / photo.height());
                break;
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_CANCEL:
                grab = 0;
                break;
            default:
                return true;
        }
        lastX = x;
        lastY = y;
        invalidate();
        return true;
    }

    private int at(float x, float y) {
        float near = ui.dp(28);
        RectF out = new RectF(frame);
        out.inset(-near, -near);
        if (!out.contains(x, y)) return 0;
        // in a small frame the nearer side
        float dl = Math.abs(x - frame.left), dr = Math.abs(x - frame.right);
        float dt = Math.abs(y - frame.top), db = Math.abs(y - frame.bottom);
        int h = Math.min(dl, dr) > near ? 0 : dl < dr ? LEFT : RIGHT;
        int v = Math.min(dt, db) > near ? 0 : dt < db ? TOP : BOTTOM;
        if (ratio > 0 && (h == 0 || v == 0)) return MOVE;  // of a fixed shape only the corners
        return h | v | (h + v == 0 ? MOVE : 0);
    }

    private void drag(float dx, float dy) {
        RectF c = edit.crop;
        if (grab == MOVE) {
            c.offset(clamp(dx, -c.left, 1 - c.right), clamp(dy, -c.top, 1 - c.bottom));
            return;
        }
        float minW = Math.min(c.width(), ui.dp(48) / photo.width());
        float minH = Math.min(c.height(), ui.dp(48) / photo.height());
        if (ratio > 0) {
            float k = c.width() / c.height();
            boolean left = (grab & LEFT) != 0, top = (grab & TOP) != 0;
            float most = Math.min(left ? c.right : 1 - c.left, (top ? c.bottom : 1 - c.top) * k);
            float w = Math.min(most, Math.max(Math.max(minW, minH * k), c.width() + (left ? -dx : dx)));
            if (left) c.left = c.right - w; else c.right = c.left + w;
            if (top) c.top = c.bottom - w / k; else c.bottom = c.top + w / k;
            return;
        }
        if ((grab & LEFT) != 0) c.left = clamp(c.left + dx, 0, c.right - minW);
        if ((grab & RIGHT) != 0) c.right = clamp(c.right + dx, c.left + minW, 1);
        if ((grab & TOP) != 0) c.top = clamp(c.top + dy, 0, c.bottom - minH);
        if ((grab & BOTTOM) != 0) c.bottom = clamp(c.bottom + dy, c.top + minH, 1);
    }

    private static float clamp(float v, float least, float most) { return Math.max(least, Math.min(most, v)); }
}
