package io.github.harryl0l.a17.gallery;

import android.content.Context;
import android.graphics.Bitmap;
import android.net.Uri;
import android.os.CancellationSignal;
import android.os.Handler;
import android.os.Looper;
import android.util.LruCache;
import android.util.Size;
import java.util.ArrayDeque;

/** Small pictures for the grid, the newest request first. */
final class Thumbs {
    interface Target { void onThumb(Item i, Bitmap b); }

    private static final class Job {
        Item item;
        Target target;
        int size;
        volatile CancellationSignal cancel = new CancellationSignal();
    }

    private final Context c;
    private final Handler ui = new Handler(Looper.getMainLooper());
    private final ArrayDeque<Job> jobs = new ArrayDeque<>();
    private final LruCache<String, Bitmap> cache =
            new LruCache<String, Bitmap>((int) Math.min(Runtime.getRuntime().maxMemory() / 4, 96 << 20)) {
                @Override protected int sizeOf(String k, Bitmap b) { return b.getAllocationByteCount(); }
            };
    private boolean closed;

    Thumbs(Context c) {
        this.c = c;
        for (int i = 0; i < 3; i++) {
            boolean videos = i == 2;  // which are slow: photos don't wait for them
            Thread t = new Thread(() -> work(videos), "thumbs");
            t.setPriority(Thread.MIN_PRIORITY + 1);
            t.start();
        }
    }

    private static String key(Item i, int size) { return i.uri + " " + i.time + " " + i.size + " " + size; }

    Bitmap cached(Item i, int size) { return cache.get(key(i, size)); }

    /** Any size at hand (the viewer, until the photo is there). */
    Bitmap cached(Item i) {
        for (int s : new int[] {512, 320}) if (cached(i, s) != null) return cached(i, s);
        return null;
    }

    static int bucket(int px) { return px > 320 ? 512 : 320; }

    Object load(Item i, int size, Target t) {
        Job j = new Job();
        j.item = i;
        j.size = size;
        j.target = t;
        synchronized (jobs) {
            jobs.addFirst(j);
            jobs.notifyAll();
        }
        return j;
    }

    void cancel(Object job) {
        Job j = (Job) job;
        synchronized (jobs) {
            jobs.remove(j);
        }
        j.target = null;
        j.cancel.cancel();
    }

    void close() {
        synchronized (jobs) {
            closed = true;
            jobs.clear();
            jobs.notifyAll();
        }
    }

    private Job next(boolean videos) {
        Job other = null;
        for (Job j : jobs) {
            if (j.item.video == videos) return j;
            if (other == null) other = j;
        }
        return videos ? other : null;
    }

    private void work(boolean videos) {
        while (true) {
            Job j;
            synchronized (jobs) {
                while ((j = next(videos)) == null && !closed) {
                    try {
                        jobs.wait();
                    } catch (InterruptedException e) {
                        return;
                    }
                }
                if (closed) return;
                jobs.remove(j);
            }
            Bitmap b = null;
            try {
                b = c.getContentResolver().loadThumbnail(j.item.uri, new Size(j.size, j.size), j.cancel);
            } catch (Exception | OutOfMemoryError e) {
                // cancelled, or a file that can't be read: it stays a plain tile
            }
            if (b == null) continue;
            cache.put(key(j.item, j.size), b);
            Bitmap done = b;
            Job of = j;
            ui.post(() -> {
                Target t = of.target;
                if (t != null) t.onThumb(of.item, done);
            });
        }
    }
}
