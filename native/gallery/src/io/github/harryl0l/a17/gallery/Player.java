package io.github.harryl0l.a17.gallery;

import android.content.res.ColorStateList;
import android.media.AudioAttributes;
import android.media.AudioFocusRequest;
import android.media.AudioManager;
import android.media.MediaPlayer;
import android.view.Gravity;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.View;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.SeekBar;
import android.widget.TextView;

/** Plays the viewer's video: a SurfaceView over the photo, and its controls. */
final class Player implements SurfaceHolder.Callback, SeekBar.OnSeekBarChangeListener {
    final SurfaceView view;
    final LinearLayout controls;
    private final Ui ui;
    private final Item item;
    private final Runnable failed;
    private MediaPlayer mp;    // once prepared
    private MediaPlayer made;  // for io alone
    private final AudioManager audio;
    private final AudioAttributes aa;
    private final AudioFocusRequest focus;
    private final ImageView button;
    private final SeekBar seek;
    private final TextView time;
    private boolean prepared, dragging, wanted = true, opening;
    private volatile boolean released;
    private SurfaceHolder surface;
    // Making, opening and closing one wait for the media service: not on the main thread
    private final java.util.concurrent.ExecutorService io = java.util.concurrent.Executors.newSingleThreadExecutor();

    Player(Ui ui, Item item, Runnable failed) {
        this.ui = ui;
        this.item = item;
        this.failed = failed;
        audio = ui.c.getSystemService(AudioManager.class);
        aa = new AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_MEDIA)
                .setContentType(AudioAttributes.CONTENT_TYPE_MOVIE).build();
        focus = new AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN).setAudioAttributes(aa)
                .setOnAudioFocusChangeListener(f -> { if (f < 0) pause(); }).build();
        view = new SurfaceView(ui.c);
        view.setLayoutParams(new FrameLayout.LayoutParams(-1, -1, Gravity.CENTER));
        view.getHolder().addCallback(this);
        controls = ui.toolbar(ui.high);
        button = ui.button(Ui.PAUSE, "Pause", ui.onPrimary, ui.primary, v -> toggle());
        controls.addView(button);
        seek = new SeekBar(ui.c);
        seek.setProgressTintList(ColorStateList.valueOf(ui.primary));
        seek.setThumbTintList(ColorStateList.valueOf(ui.primary));
        seek.setOnSeekBarChangeListener(this);
        controls.addView(seek, new LinearLayout.LayoutParams(0, -2, 1));
        time = ui.label("", 13, 500, ui.faint);
        time.setPadding(0, 0, ui.dp(12), 0);
        controls.addView(time);
        view.addOnLayoutChangeListener((v, l, t, r, b, ol, ot, or, ob) -> {
            if (r - l != or - ol || b - t != ob - ot) view.post(this::fit);
        });
    }

    // Its answers come on the main thread
    private void open() {
        try {
            MediaPlayer m = made = new MediaPlayer();
            m.setAudioAttributes(aa);
            m.setOnPreparedListener(x -> {
                if (released) return;
                mp = m;
                prepared = true;
                if (surface != null) mp.setDisplay(surface);
                seek.setMax(mp.getDuration());
                fit();
                if (wanted) play();
                tick();
            });
            m.setOnVideoSizeChangedListener((x, w, h) -> fit());
            m.setOnCompletionListener(x -> {
                wanted = false;
                if (!released) showButton();
            });
            m.setOnErrorListener((x, what, extra) -> {
                if (!released) failed.run();
                return true;
            });
            m.setDataSource(ui.c, item.uri);
            m.prepareAsync();
        } catch (Exception e) {
            android.util.Log.w("gallery", "can't play " + item.uri, e);
            view.post(() -> { if (!released) failed.run(); });
        }
    }

    private void fit() {
        View p = (View) view.getParent();
        if (released || !prepared || p == null || mp.getVideoWidth() <= 0 || mp.getVideoHeight() <= 0) return;
        float s = Math.min(p.getWidth() / (float) mp.getVideoWidth(), p.getHeight() / (float) mp.getVideoHeight());
        FrameLayout.LayoutParams lp = (FrameLayout.LayoutParams) view.getLayoutParams();
        int w = Math.round(mp.getVideoWidth() * s), h = Math.round(mp.getVideoHeight() * s);
        if (lp.width == w && lp.height == h) return;
        lp.width = w;
        lp.height = h;
        view.setLayoutParams(lp);
    }

    private void play() {
        audio.requestAudioFocus(focus);
        wanted = true;
        mp.start();
        view.setKeepScreenOn(true);
        showButton();
    }

    void pause() {
        wanted = false;
        if (released || !prepared) return;
        if (mp.isPlaying()) mp.pause();
        view.setKeepScreenOn(false);
        showButton();
    }

    void toggle() {
        if (!prepared) wanted = !wanted;
        else if (mp.isPlaying()) pause();
        else play();
        showButton();
    }

    private void showButton() {
        boolean on = prepared ? mp.isPlaying() : wanted;
        button.setImageDrawable(new Ui.Icon(on ? Ui.PAUSE : Ui.PLAY, ui.onPrimary, ui.dp(24)));
        button.setContentDescription(on ? "Pause" : "Play");
    }

    private void tick() {
        if (released) return;
        if (!dragging) seek.setProgress(mp.getCurrentPosition());
        time.setText(Item.clock(seek.getProgress()) + " / " + Item.clock(mp.getDuration()));
        controls.postDelayed(this::tick, 250);
    }

    @Override public void surfaceCreated(SurfaceHolder h) {
        if (released) return;
        surface = h;
        if (prepared) {
            mp.setDisplay(h);
            mp.seekTo(mp.getCurrentPosition(), MediaPlayer.SEEK_CLOSEST);  // a picture again, back from elsewhere
            return;
        }
        if (opening) return;
        opening = true;
        io.execute(this::open);
    }

    @Override public void surfaceChanged(SurfaceHolder h, int f, int w, int hh) {}

    @Override public void surfaceDestroyed(SurfaceHolder h) {
        if (released) return;
        pause();
        surface = null;
        if (prepared) mp.setDisplay(null);
    }

    void release() {
        released = true;
        io.execute(() -> { if (made != null) made.release(); });
        io.shutdown();
        audio.abandonAudioFocusRequest(focus);
    }

    @Override public void onProgressChanged(SeekBar s, int p, boolean user) {
        if (user && prepared) mp.seekTo(p, MediaPlayer.SEEK_CLOSEST);
    }
    @Override public void onStartTrackingTouch(SeekBar s) { dragging = true; }
    @Override public void onStopTrackingTouch(SeekBar s) { dragging = false; }
}
