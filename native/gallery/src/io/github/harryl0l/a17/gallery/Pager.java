package io.github.harryl0l.a17.gallery;

import android.animation.ValueAnimator;
import android.graphics.Canvas;
import android.graphics.ImageDecoder;
import android.graphics.RectF;
import android.graphics.Bitmap;
import android.graphics.drawable.AnimatedImageDrawable;
import android.graphics.drawable.BitmapDrawable;
import android.graphics.drawable.Drawable;
import android.view.GestureDetector;
import android.view.MotionEvent;
import android.view.ScaleGestureDetector;
import android.view.View;
import android.view.animation.DecelerateInterpolator;
import android.widget.OverScroller;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/** Photos full screen: swipe between them, pinch or double tap to zoom, pull down to close. */
final class Pager extends View {
    interface Listener {
        void onPage(int index);
        void onTap();
        void onPull(float amount);  // 0..1 while pulled down
        void onClose();
    }

    private static final int BIG = 4096;  // the largest side decoded, for zooming in
    private static final class Page {
        Drawable d;
        boolean full, big, asked, askedFull, failed;
    }

    private final Thumbs thumbs;
    private final Listener listener;
    private final ExecutorService decoder = Executors.newFixedThreadPool(2);
    private final Map<Item, Page> pages = new HashMap<>();
    private final GestureDetector gestures;
    private final ScaleGestureDetector pinch;
    private final OverScroller fling;
    private final int gap;
    private List<Item> items;
    private int index;
    private float scale = 1, x, y;  // of the current photo: beyond fitting, and off the centre
    private float slide, pull;      // the row of photos sideways, this one downwards
    private int mode;               // of this touch: 0 undecided, 1 sideways, 2 pull, 3 pan or zoom
    private ValueAnimator anim;
    private boolean closed;

    Pager(Ui ui, Thumbs thumbs, List<Item> items, int index, Listener l) {
        super(ui.c);
        this.thumbs = thumbs;
        this.items = items;
        this.index = index;
        listener = l;
        gap = ui.dp(24);
        fling = new OverScroller(ui.c);
        pinch = new ScaleGestureDetector(ui.c, new ScaleGestureDetector.SimpleOnScaleGestureListener() {
            @Override public boolean onScaleBegin(ScaleGestureDetector d) {
                if (item().video || slide != 0 || pull != 0) return false;
                mode = 3;
                return true;
            }
            @Override public boolean onScale(ScaleGestureDetector d) {
                zoom(Math.max(.6f, Math.min(scale * d.getScaleFactor(), maxScale() * 1.3f)),
                        d.getFocusX(), d.getFocusY());
                return true;
            }
        });
        pinch.setQuickScaleEnabled(false);
        gestures = new GestureDetector(ui.c, new GestureDetector.SimpleOnGestureListener() {
            @Override public boolean onDown(MotionEvent e) { return true; }
            @Override public boolean onSingleTapConfirmed(MotionEvent e) { listener.onTap(); return true; }
            @Override public boolean onDoubleTap(MotionEvent e) {
                if (item().video) return false;
                mode = 3;
                animateZoom(scale > 1.05f ? 1 : Math.min(Math.max(2.5f, fill()), maxScale()), e.getX(), e.getY());
                return true;
            }
            @Override public boolean onScroll(MotionEvent a, MotionEvent b, float dx, float dy) {
                if (pinch.isInProgress() || b.getPointerCount() > 1) return true;
                if (mode == 0) {
                    boolean across = Math.abs(dx) > Math.abs(dy);
                    if (scale > 1.01f) mode = across && atEdge(dx) ? 1 : 3;
                    else mode = across ? 1 : dy < 0 ? 2 : 4;
                }
                if (mode == 1) {
                    slide -= index == 0 && slide - dx > 0 || index == Pager.this.items.size() - 1 && slide - dx < 0
                            ? dx / 3 : dx;
                } else if (mode == 2) {
                    pull = Math.max(0, pull - dy);
                    listener.onPull(Math.min(1, pull / (getHeight() / 3f)));
                } else if (mode == 3) {
                    x -= dx;
                    y -= dy;
                    clamp();
                }
                invalidate();
                return true;
            }
            @Override public boolean onFling(MotionEvent a, MotionEvent b, float vx, float vy) {
                if (mode == 1) {
                    int to = Math.abs(vx) > ui.dp(300) ? (vx < 0 ? 1 : -1) : 0;
                    if (to * slide > 0) to = 0;  // back the way it came
                    settle(to);
                    mode = 5;
                } else if (mode == 2 && vy > ui.dp(800)) {
                    mode = 5;
                    listener.onClose();
                } else if (mode == 3 && scale > 1) {
                    RectF r = limits();
                    fling.fling((int) x, (int) y, (int) vx, (int) vy, (int) r.left, (int) r.right,
                            (int) r.top, (int) r.bottom);
                    postInvalidateOnAnimation();
                }
                return true;
            }
        });
    }

    Item item() { return items.get(index); }
    int index() { return index; }

    /** The list changed (a deletion): show what is at i now. */
    void setItems(List<Item> l, int i) {
        items = l;
        index = Math.max(0, Math.min(i, l.size() - 1));
        reset();
        listener.onPage(index);
    }

    void close() {
        closed = true;
        decoder.shutdownNow();
        for (Page p : pages.values()) stop(p);
        pages.clear();
    }

    private static void stop(Page p) {
        if (p.d instanceof AnimatedImageDrawable) ((AnimatedImageDrawable) p.d).stop();
    }

    private void reset() {
        if (anim != null) anim.cancel();
        fling.forceFinished(true);
        scale = 1;
        x = y = slide = pull = 0;
        invalidate();
    }

    @Override public boolean onTouchEvent(MotionEvent e) {
        int a = e.getActionMasked();
        if (a == MotionEvent.ACTION_DOWN) {
            mode = 0;
            fling.forceFinished(true);
            if (anim != null) anim.end();  // null once over: end() would run it again
        }
        pinch.onTouchEvent(e);
        gestures.onTouchEvent(e);
        if (a == MotionEvent.ACTION_UP || a == MotionEvent.ACTION_CANCEL) {
            if (mode == 1) {
                settle(Math.abs(slide) > getWidth() / 2f ? (slide < 0 ? 1 : -1) : 0);
            } else if (mode == 2) {
                if (a == MotionEvent.ACTION_UP && pull > getHeight() / 6f) listener.onClose();
                else animate(pull, 0, v -> { pull = v; listener.onPull(Math.min(1, v / (getHeight() / 3f))); }, null);
            } else if (scale < 1) {
                animateZoom(1, getWidth() / 2f, getHeight() / 2f);
            } else if (scale > maxScale()) {
                animateZoom(maxScale(), pinch.getFocusX(), pinch.getFocusY());
            }
        }
        return true;
    }

    private interface Step { void at(float v); }

    private void animate(float from, float to, Step step, Runnable end) {
        if (anim != null) anim.cancel();
        ValueAnimator n = ValueAnimator.ofFloat(from, to).setDuration(260);
        n.setInterpolator(new DecelerateInterpolator(1.8f));
        n.addUpdateListener(v -> {
            step.at((float) v.getAnimatedValue());
            invalidate();
        });
        n.addListener(new android.animation.AnimatorListenerAdapter() {
            boolean off;
            @Override public void onAnimationCancel(android.animation.Animator a) { off = true; }
            @Override public void onAnimationEnd(android.animation.Animator a) {
                if (anim == a) anim = null;
                if (!off && end != null) end.run();
            }
        });
        anim = n;
        n.start();
    }

    private void settle(int by) {
        int to = index + by;
        if (to < 0 || to >= items.size()) by = 0;
        int go = by;
        animate(slide, -go * (getWidth() + gap), v -> slide = v, () -> {
            if (go == 0) return;
            index += go;
            reset();
            listener.onPage(index);
        });
    }

    private void animateZoom(float to, float fx, float fy) {
        animate(scale, to, v -> zoom(v, fx, fy), null);
    }

    // Keeps what is under fx,fy there.
    private void zoom(float to, float fx, float fy) {
        float cx = fx - getWidth() / 2f, cy = fy - getHeight() / 2f, k = to / scale;
        x = cx - (cx - x) * k;
        y = cy - (cy - y) * k;
        scale = to;
        clamp();
        if (scale > 1.2f) load(item(), true);
        invalidate();
    }

    private RectF fit(Drawable d) {
        float w = d == null ? 1 : Math.max(1, d.getIntrinsicWidth());
        float h = d == null ? 1 : Math.max(1, d.getIntrinsicHeight());
        float s = Math.min(getWidth() / w, getHeight() / h);
        return new RectF(-w * s / 2, -h * s / 2, w * s / 2, h * s / 2);
    }

    private Drawable drawable(Item i) {
        Page p = pages.get(i);
        return p == null ? null : p.d;
    }

    private float fill() {
        RectF r = fit(drawable(item()));
        return Math.max(getWidth() / r.width(), getHeight() / r.height());
    }

    private float maxScale() { return Math.max(6, fill() * 2); }

    private RectF limits() {
        RectF r = fit(drawable(item()));
        float mx = Math.max(0, (r.width() * scale - getWidth()) / 2);
        float my = Math.max(0, (r.height() * scale - getHeight()) / 2);
        return new RectF(-mx, -my, mx, my);
    }

    private void clamp() {
        RectF r = limits();
        x = Math.max(r.left, Math.min(x, r.right));
        y = Math.max(r.top, Math.min(y, r.bottom));
    }

    private boolean atEdge(float dx) {
        RectF r = limits();
        return dx > 0 ? x <= r.left + 1 : x >= r.right - 1;
    }

    @Override protected void onSizeChanged(int w, int h, int ow, int oh) { reset(); }

    @Override protected void onDraw(Canvas v) {
        if (fling.computeScrollOffset()) {
            x = fling.getCurrX();
            y = fling.getCurrY();
            postInvalidateOnAnimation();
        }
        draw(v, index, slide);
        // The neighbours are decoded once the current one is there
        Page now = pages.get(item());
        boolean ready = now != null && (now.full || now.failed || item().video);
        for (int n : new int[] {index + 1, index - 1}) {
            if (n < 0 || n >= items.size()) continue;
            if (ready) load(items.get(n), false);
            if (slide != 0) draw(v, n, slide + (n - index) * (getWidth() + gap));
        }
        pages.entrySet().removeIf(e -> {
            int at = -1;
            for (int n = Math.max(0, index - 1); n <= Math.min(items.size() - 1, index + 1); n++) {
                if (items.get(n).equals(e.getKey())) at = n;
            }
            if (at < 0) stop(e.getValue());
            return at < 0;
        });
    }

    private void draw(Canvas v, int n, float dx) {
        if (Math.abs(dx) >= getWidth() + gap) return;
        Item i = items.get(n);
        load(i, false);
        Drawable d = drawable(i);
        if (d == null) return;
        RectF r = fit(d);
        v.save();
        v.translate(getWidth() / 2f + dx, getHeight() / 2f);
        if (n == index) {
            float s = scale * (1 - .3f * Math.min(1, pull / getHeight()));
            v.translate(x, y + pull);
            v.scale(s, s);
        }
        v.translate(r.left, r.top);
        v.scale(r.width() / Math.max(1, d.getIntrinsicWidth()), r.height() / Math.max(1, d.getIntrinsicHeight()));
        d.setBounds(0, 0, d.getIntrinsicWidth(), d.getIntrinsicHeight());
        d.draw(v);
        v.restore();
    }

    @Override protected boolean verifyDrawable(Drawable d) {
        for (Page p : pages.values()) if (p.d == d) return true;
        return super.verifyDrawable(d);
    }

    // First at the screen's size; the whole photo only when zoomed into.
    private void load(Item i, boolean big) {
        Page p = pages.get(i);
        if (p == null) {
            pages.put(i, p = new Page());
            Bitmap b = thumbs.cached(i);
            if (b != null) p.d = new BitmapDrawable(getResources(), b);
        }
        if (closed || p.failed || (big ? p.askedFull : p.asked)) return;
        p.asked = true;
        if (big) p.askedFull = true;
        Page page = p;
        int side = big ? BIG : Math.max(getWidth(), getHeight());
        if (side == 0) { p.asked = false; return; }
        decoder.execute(() -> {
            Drawable d = null;
            try {
                if (i.video) {
                    Bitmap b = i.id != 0
                            ? getContext().getContentResolver().loadThumbnail(i.uri,
                                    new android.util.Size(side, side), null)
                            : frame(i);
                    if (b != null) d = new BitmapDrawable(getResources(), b);
                } else {
                    d = ImageDecoder.decodeDrawable(
                            ImageDecoder.createSource(getContext().getContentResolver(), i.uri), (dec, info, src) -> {
                                float s = Math.min(1, side / (float) Math.max(info.getSize().getWidth(),
                                        info.getSize().getHeight()));
                                if (s < 1) dec.setTargetSize(Math.max(1, Math.round(info.getSize().getWidth() * s)),
                                        Math.max(1, Math.round(info.getSize().getHeight() * s)));
                                dec.setOnPartialImageListener(e -> true);
                            });
                }
            } catch (Exception | OutOfMemoryError e) {
                android.util.Log.w("gallery", "can't show " + i.uri, e);
            }
            Drawable done = d;
            post(() -> {
                if (closed || pages.get(i) != page) return;
                if (done == null) {
                    page.failed = !page.full;
                    invalidate();
                    return;
                }
                if (page.big && !big) return;  // the whole photo was quicker
                page.big = big;
                stop(page);
                page.d = done;
                page.full = true;
                done.setCallback(this);
                if (done instanceof AnimatedImageDrawable) {
                    ((AnimatedImageDrawable) done).start();
                    page.askedFull = true;
                }
                invalidate();
            });
        });
    }

    boolean failed() {
        Page p = pages.get(item());
        return p != null && p.failed;
    }

    private Bitmap frame(Item i) throws Exception {
        android.media.MediaMetadataRetriever m = new android.media.MediaMetadataRetriever();
        try {
            m.setDataSource(getContext(), i.uri);
            return m.getFrameAtTime();
        } finally {
            m.release();
        }
    }
}
