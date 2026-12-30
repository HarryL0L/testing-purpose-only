package io.github.harryl0l.a17.gallery;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.ContentResolver;
import android.content.ContentValues;
import android.content.Intent;
import android.content.res.ColorStateList;
import android.database.Cursor;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.ColorMatrixColorFilter;
import android.graphics.ColorSpace;
import android.graphics.ImageDecoder;
import android.graphics.Paint;
import android.graphics.RectF;
import android.media.ExifInterface;
import android.net.Uri;
import android.os.Bundle;
import android.os.ParcelFileDescriptor;
import android.provider.MediaStore;
import android.view.Gravity;
import android.view.View;
import android.view.WindowInsets;
import android.widget.FrameLayout;
import android.widget.HorizontalScrollView;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.SeekBar;
import android.widget.TextView;
import android.widget.Toast;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;

/**
 * Crops, turns and colours a photo, and saves that as a new one beside it. (The
 * image's own editor can't start: its build's shrinker took its filters'
 * constructors, which are only called by reflection.) Also cuts a part out of one
 * for another app, whose old screen has no visible way to say done.
 */
public class EditActivity extends Activity {
    private static final int PREVIEW = 2048;
    private static final long MOST = 40_000_000;  // pixels; twice 4 bytes of each while saving
    private static final int CROP = 0, ADJUST = 1, FILTER = 2;
    private static final String[] TABS = {"Crop", "Adjust", "Filters"};
    private static final String[] SHAPES = {"Free", "Original", "Square", "4:3", "3:4", "16:9", "9:16"};
    private static final float[] RATIOS = {0, -1, 1, 4 / 3f, 3 / 4f, 16 / 9f, 9 / 16f};
    private static final String[] KEEP = {ExifInterface.TAG_DATETIME, ExifInterface.TAG_DATETIME_ORIGINAL,
            ExifInterface.TAG_DATETIME_DIGITIZED, ExifInterface.TAG_OFFSET_TIME,
            ExifInterface.TAG_OFFSET_TIME_ORIGINAL, ExifInterface.TAG_OFFSET_TIME_DIGITIZED,
            ExifInterface.TAG_MAKE, ExifInterface.TAG_MODEL, ExifInterface.TAG_GPS_LATITUDE,
            ExifInterface.TAG_GPS_LATITUDE_REF, ExifInterface.TAG_GPS_LONGITUDE,
            ExifInterface.TAG_GPS_LONGITUDE_REF, ExifInterface.TAG_GPS_ALTITUDE,
            ExifInterface.TAG_GPS_ALTITUDE_REF};

    private Ui ui;
    private Uri uri;
    private String mime;
    private Edit edit;
    private EditView view;
    private Bitmap small;  // the filters' samples
    private TextView save;
    private LinearLayout tabs, tools;
    private int tab = CROP, shape, adjusting;
    private boolean saving, fixed;

    /** For another app: the shape and size are its choice, and so is where it goes. */
    protected boolean cropOnly() { return false; }

    @Override
    protected void onCreate(Bundle saved) {
        setTheme(android.R.style.Theme_DeviceDefault);
        requestWindowFeature(android.view.Window.FEATURE_NO_TITLE);
        super.onCreate(saved);
        ui = new Ui(this, true);
        uri = getIntent().getData();
        if (uri == null) uri = getIntent().getParcelableExtra(Intent.EXTRA_STREAM);
        if (uri == null) {
            finish();
            return;
        }
        mime = getContentResolver().getType(uri);
        if (mime == null) mime = getIntent().getType();
        getWindow().setDecorFitsSystemWindows(false);
        getWindow().setStatusBarColor(0);
        getWindow().setNavigationBarColor(0);
        getWindow().setNavigationBarContrastEnforced(false);

        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setBackgroundColor(Color.BLACK);
        LinearLayout top = new LinearLayout(this);
        top.setGravity(Gravity.CENTER_VERTICAL);
        top.addView(ui.button(Ui.CLOSE, "Close", ui.text, ui.high, v -> onBackPressed()));
        String done = cropOnly() ? "Done" : "Save";
        top.addView(new View(this), new LinearLayout.LayoutParams(0, 1, 1));
        save = pill(done, ui.onPrimary, ui.primary, v -> save());
        top.addView(save);
        root.addView(top);
        view = new EditView(ui);
        LinearLayout.LayoutParams vp = new LinearLayout.LayoutParams(-1, 0, 1);
        vp.setMargins(0, ui.dp(12), 0, ui.dp(12));
        root.addView(view, vp);
        tools = new LinearLayout(this);
        tools.setOrientation(LinearLayout.VERTICAL);
        tools.setGravity(Gravity.CENTER);
        root.addView(tools, new LinearLayout.LayoutParams(-1, ui.dp(116)));
        tabs = ui.toolbar(ui.high);
        LinearLayout.LayoutParams bp = new LinearLayout.LayoutParams(-2, -2);
        bp.gravity = Gravity.CENTER_HORIZONTAL;
        bp.topMargin = ui.dp(8);
        root.addView(tabs, bp);
        root.setOnApplyWindowInsetsListener((v, in) -> {
            android.graphics.Insets i = in.getInsets(
                    WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
            top.setPadding(ui.dp(12), ui.dp(8), ui.dp(12), 0);
            v.setPadding(i.left, i.top, i.right, i.bottom + ui.dp(12));
            return in;
        });
        setContentView(root);
        showTab(CROP);
        setReady(false);
        new Thread(() -> {
            int[] size = new int[2];
            Bitmap b = decode(PREVIEW, Long.MAX_VALUE, size);
            Bitmap s = b == null ? null : square(b, ui.dp(64));
            runOnUiThread(() -> {
                if (isDestroyed()) return;
                if (b == null) {
                    Toast.makeText(this, "This photo can't be edited", Toast.LENGTH_LONG).show();
                    finish();
                    return;
                }
                edit = new Edit(size[0], size[1]);
                small = s;
                view.bitmap = b;
                view.edit = edit;
                if (cropOnly()) {
                    int[] shape = wanted("aspectX", "aspectY");
                    if (shape == null) shape = wanted("outputX", "outputY");
                    if (shape != null) edit.shape(view.ratio = shape[0] / (float) shape[1]);
                    fixed = shape != null;
                }
                view.refresh();
                showTab(tab);
                setReady(true);
            });
        }, "edit-load").start();
    }

    private void setReady(boolean on) {
        save.setEnabled(on);
        save.setAlpha(on ? 1 : .4f);
    }

    /** Null: it can't be. Its own size (upright) goes to size. */
    private Bitmap decode(int side, long pixels, int[] size) {
        try {
            return ImageDecoder.decodeBitmap(ImageDecoder.createSource(getContentResolver(), uri), (d, info, src) -> {
                int w = info.getSize().getWidth(), h = info.getSize().getHeight();
                size[0] = w;
                size[1] = h;
                double s = Math.min(side / (double) Math.max(w, h), Math.sqrt(pixels / ((double) w * h)));
                if (s < 1) d.setTargetSize(Math.max(1, (int) (w * s)), Math.max(1, (int) (h * s)));
                d.setAllocator(ImageDecoder.ALLOCATOR_SOFTWARE);
                d.setTargetColorSpace(ColorSpace.get(ColorSpace.Named.SRGB));
            });
        } catch (Exception | OutOfMemoryError e) {
            android.util.Log.w("gallery", "can't edit " + uri, e);
            return null;
        }
    }

    private static Bitmap square(Bitmap b, int side) {
        Bitmap out = Bitmap.createBitmap(side, side, Bitmap.Config.ARGB_8888);
        float s = side / (float) Math.min(b.getWidth(), b.getHeight());
        Canvas c = new Canvas(out);
        c.translate((side - b.getWidth() * s) / 2, (side - b.getHeight() * s) / 2);
        c.scale(s, s);
        c.drawBitmap(b, 0, 0, new Paint(Paint.FILTER_BITMAP_FLAG));
        return out;
    }

    // --- the tools

    private TextView pill(String s, int color, int background, View.OnClickListener l) {
        TextView t = ui.label(s, 15, 600, color);
        t.setGravity(Gravity.CENTER);
        t.setPadding(ui.dp(18), 0, ui.dp(18), 0);
        t.setMinWidth(ui.dp(48));
        t.setBackground(ui.shape(background, -1, color));
        t.setOnClickListener(l);
        t.setLayoutParams(new LinearLayout.LayoutParams(-2, ui.dp(48)));
        return t;
    }

    /** One of a row of choices. */
    private TextView chip(String s, boolean on, View.OnClickListener l) {
        TextView t = pill(s, on ? ui.onContainer : ui.text, on ? ui.container : ui.low, l);
        t.setTextSize(14);
        t.setSelected(on);
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(-2, ui.dp(40));
        p.setMargins(ui.dp(4), 0, ui.dp(4), 0);
        t.setLayoutParams(p);
        return t;
    }

    private void showTab(int to) {
        tab = to;
        tabs.removeAllViews();
        for (int i = 0; i < TABS.length; i++) {
            int n = i;
            TextView t = pill(TABS[i], i == to ? ui.onPrimary : ui.text, i == to ? ui.primary : 0, v -> showTab(n));
            t.setSelected(i == to);
            tabs.addView(t);
        }
        tabs.setVisibility(cropOnly() ? View.GONE : View.VISIBLE);
        view.setCropping(to == CROP);
        showTools();
    }

    private LinearLayout row(int height) {
        int at = 0;
        // Choosing one rebuilds the row: keep its place
        if (tools.getTag() == (Integer) tab && tools.getChildCount() > 0
                && tools.getChildAt(tools.getChildCount() - 1) instanceof HorizontalScrollView) {
            at = tools.getChildAt(tools.getChildCount() - 1).getScrollX();
        }
        tools.removeAllViews();
        tools.setTag(tab);
        HorizontalScrollView s = new HorizontalScrollView(this);
        s.setHorizontalScrollBarEnabled(false);
        s.setFillViewport(true);
        LinearLayout l = new LinearLayout(this);
        l.setGravity(Gravity.CENTER);
        l.setPadding(ui.dp(12), 0, ui.dp(12), 0);
        s.addView(l, new FrameLayout.LayoutParams(-2, -1));
        tools.addView(s, new LinearLayout.LayoutParams(-1, ui.dp(height)));
        int x = at;
        if (x > 0) s.addOnLayoutChangeListener(new View.OnLayoutChangeListener() {
            @Override public void onLayoutChange(View v, int a, int b, int c, int d, int e, int f, int g, int h) {
                v.removeOnLayoutChangeListener(this);
                v.setScrollX(x);
            }
        });
        return l;
    }

    private void showTools() {
        if (tab == CROP) {
            LinearLayout l = row(56);
            l.addView(ui.button(Ui.ROTATE, "Rotate", ui.text, ui.low, v -> {
                if (edit == null) return;
                edit.rotate();
                if (shape > 1) applyShape();
                if (fixed) edit.shape(view.ratio);
                changed();
            }));
            ImageView f = ui.button(Ui.FLIP, "Flip", ui.text, ui.low, v -> {
                if (edit == null) return;
                edit.flip();
                changed();
            });
            ((LinearLayout.LayoutParams) f.getLayoutParams()).setMargins(ui.dp(8), 0, ui.dp(8), 0);
            l.addView(f);
            for (int i = 0; i < SHAPES.length && !fixed; i++) {
                int n = i;
                l.addView(chip(SHAPES[i], i == shape, v -> {
                    if (edit == null) return;
                    shape = n;
                    applyShape();
                    changed();
                    showTools();
                }));
            }
        } else if (tab == ADJUST) {
            LinearLayout l = row(52);
            for (int i = 0; i < Edit.ADJUST.length; i++) {
                int n = i;
                l.addView(chip(Edit.ADJUST[i], i == adjusting, v -> {
                    adjusting = n;
                    showTools();
                }));
            }
            LinearLayout s = new LinearLayout(this);
            s.setGravity(Gravity.CENTER_VERTICAL);
            s.setPadding(ui.dp(20), 0, ui.dp(20), 0);
            int now = edit == null ? 0 : edit.adjust[adjusting];
            TextView value = ui.label(String.valueOf(now), 14, 600, ui.text);
            value.setGravity(Gravity.CENTER);
            SeekBar bar = new SeekBar(this);
            bar.setMin(-100);
            bar.setMax(100);
            bar.setProgress(now);
            bar.setContentDescription(Edit.ADJUST[adjusting]);
            bar.setProgressTintList(ColorStateList.valueOf(ui.primary));
            bar.setThumbTintList(ColorStateList.valueOf(ui.primary));
            bar.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
                @Override public void onProgressChanged(SeekBar b, int p, boolean user) {
                    if (!user || edit == null) return;
                    if (Math.abs(p) < 4) p = 0;  // the middle is easy to find
                    edit.adjust[adjusting] = p;
                    value.setText(String.valueOf(p));
                    changed();
                }
                @Override public void onStartTrackingTouch(SeekBar b) {}
                @Override public void onStopTrackingTouch(SeekBar b) { b.setProgress(edit == null ? 0 : edit.adjust[adjusting]); }
            });
            s.addView(bar, new LinearLayout.LayoutParams(0, -2, 1));
            s.addView(value, new LinearLayout.LayoutParams(ui.dp(48), -2));
            tools.addView(s, 0, new LinearLayout.LayoutParams(-1, ui.dp(56)));
        } else {
            LinearLayout l = row(108);
            for (int i = 0; i < Edit.FILTERS.length; i++) {
                int n = i;
                boolean on = edit != null && edit.filter == i;
                LinearLayout one = new LinearLayout(this);
                one.setOrientation(LinearLayout.VERTICAL);
                one.setGravity(Gravity.CENTER);
                ImageView p = new ImageView(this);
                p.setImageBitmap(small);
                p.setColorFilter(new ColorMatrixColorFilter(Edit.filter(i)));
                android.graphics.drawable.Drawable shape = ui.shape(ui.low, 16, 0);
                p.setBackground(shape);
                p.setClipToOutline(true);
                FrameLayout ring = new FrameLayout(this);
                ring.setPadding(ui.dp(4), ui.dp(4), ui.dp(4), ui.dp(4));
                ring.setBackground(ui.shape(on ? ui.primary : 0, 20, 0));
                ring.addView(p, new FrameLayout.LayoutParams(ui.dp(64), ui.dp(64)));
                one.addView(ring);
                TextView t = ui.label(Edit.FILTERS[i], 13, on ? 700 : 500, on ? ui.primary : ui.faint);
                t.setGravity(Gravity.CENTER);
                t.setPadding(0, ui.dp(4), 0, 0);
                one.addView(t);
                one.setSelected(on);
                one.setContentDescription(Edit.FILTERS[i]);
                one.setOnClickListener(v -> {
                    if (edit == null) return;
                    edit.filter = n;
                    changed();
                    showTools();
                });
                LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(-2, -2);
                lp.setMargins(ui.dp(3), 0, ui.dp(3), 0);
                l.addView(one, lp);
            }
        }
    }

    private void applyShape() {
        float r = RATIOS[shape];
        if (r < 0) r = edit.turnedWidth() / (float) edit.turnedHeight();
        view.ratio = r;
        if (r > 0) edit.shape(r);
    }

    private void changed() { view.refresh(); }

    // --- saving

    private void save() {
        if (saving || edit == null) return;
        if (!cropOnly() && !edit.changed()) {
            finish();
            return;
        }
        saving = true;
        setReady(false);
        save.setText("Saving…");
        new Thread(() -> {
            Intent u = null;
            try {
                u = cropOnly() ? handOver() : result(write());
            } catch (Exception | OutOfMemoryError e) {
                android.util.Log.e("gallery", "can't save", e);
            }
            Intent done = u;
            runOnUiThread(() -> {
                saving = false;
                if (done == null) {
                    if (isDestroyed()) return;
                    save.setText(cropOnly() ? "Done" : "Save");
                    setReady(true);
                    Toast.makeText(this, "The photo couldn't be saved", Toast.LENGTH_LONG).show();
                    return;
                }
                if (!cropOnly()) {
                    Toast.makeText(getApplicationContext(), "Saved as a new photo", Toast.LENGTH_SHORT).show();
                }
                setResult(RESULT_OK, done);
                finish();
            });
        }, "edit-save").start();
    }

    private static Intent result(Uri u) {
        return u == null ? null : new Intent().setData(u).addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
    }

    /** Two numbers of the other app's, or null. */
    private int[] wanted(String x, String y) {
        int a = getIntent().getIntExtra(x, 0), b = getIntent().getIntExtra(y, 0);
        return a > 0 && b > 0 ? new int[] {a, b} : null;
    }

    /** As the other app asked: into its file, in the answer, or as the wallpaper. */
    private Intent handOver() throws IOException {
        Intent in = getIntent();
        Bitmap b = render();
        if (b == null) return null;
        int[] size = wanted("outputX", "outputY");
        if (size != null && (b.getWidth() > size[0] || b.getHeight() > size[1]
                || in.getBooleanExtra("scaleUpIfNeeded", false))) {
            b = resize(b, size[0], size[1]);
        }
        Uri to = in.getParcelableExtra(MediaStore.EXTRA_OUTPUT);
        boolean answer = in.getBooleanExtra("return-data", false);
        boolean wallpaper = in.getBooleanExtra("set-as-wallpaper", false);
        Intent out = new Intent();
        if (wallpaper) android.app.WallpaperManager.getInstance(this).setBitmap(b);
        if (answer) {
            float s = 400f / Math.max(b.getWidth(), b.getHeight());  // more doesn't fit in an answer
            out.putExtra("data", s >= 1 ? b : resize(b, Math.max(1, Math.round(b.getWidth() * s)),
                    Math.max(1, Math.round(b.getHeight() * s))));
        }
        if (to != null) {
            String format = in.getStringExtra("outputFormat");
            boolean png = format != null && !format.toLowerCase(java.util.Locale.ROOT).startsWith("jp");
            try (OutputStream o = getContentResolver().openOutputStream(to, "wt")) {
                if (!b.compress(png ? Bitmap.CompressFormat.PNG : Bitmap.CompressFormat.JPEG, 95, o)) {
                    throw new IOException("compress");
                }
            }
            out.setData(to);
        } else if (!answer && !wallpaper) {
            return result(write());
        }
        return out;
    }

    // By halves: at once it is jagged
    private static Bitmap resize(Bitmap b, int w, int h) {
        while (b.getWidth() >= 2 * w && b.getHeight() >= 2 * h) {
            b = Bitmap.createScaledBitmap(b, b.getWidth() / 2, b.getHeight() / 2, true);
        }
        return Bitmap.createScaledBitmap(b, w, h, true);
    }

    private Bitmap render() {
        Bitmap in = decode(Integer.MAX_VALUE, MOST, new int[2]);
        if (in == null) return null;
        float s = in.getWidth() / (float) edit.width;
        float w = edit.turnedWidth() * s, h = edit.turnedHeight() * s;
        RectF c = edit.crop;
        Bitmap out = Bitmap.createBitmap(Math.max(1, Math.round(w * c.width())),
                Math.max(1, Math.round(h * c.height())), Bitmap.Config.ARGB_8888);
        out.setHasAlpha(in.hasAlpha());
        Canvas v = new Canvas(out);
        v.translate(-Math.round(w * c.left), -Math.round(h * c.top));
        Paint p = new Paint(Paint.FILTER_BITMAP_FLAG);
        p.setColorFilter(new ColorMatrixColorFilter(edit.colors()));
        v.drawBitmap(in, edit.matrix(in.getWidth(), in.getHeight(), new RectF(0, 0, w, h)), p);
        in.recycle();
        return out;
    }

    private Uri write() throws IOException {
        Bitmap out = render();
        if (out == null) return null;
        boolean png = "image/png".equals(mime) || out.hasAlpha();

        String name = null, folder = null;
        try (Cursor q = getContentResolver().query(uri, null, null, null, null)) {
            if (q != null && q.moveToFirst()) {
                name = column(q, MediaStore.MediaColumns.DISPLAY_NAME);
                folder = column(q, MediaStore.MediaColumns.RELATIVE_PATH);
            }
        } catch (RuntimeException e) {
            // another app's, which doesn't say
        }
        if (name == null) name = uri.getLastPathSegment() == null ? "photo" : uri.getLastPathSegment();
        name = name.substring(name.lastIndexOf('/') + 1);
        if (name.lastIndexOf('.') > 0) name = name.substring(0, name.lastIndexOf('.'));
        ContentValues values = new ContentValues();
        values.put(MediaStore.MediaColumns.DISPLAY_NAME, name + "_edited" + (png ? ".png" : ".jpg"));
        values.put(MediaStore.MediaColumns.MIME_TYPE, png ? "image/png" : "image/jpeg");
        values.put(MediaStore.MediaColumns.IS_PENDING, 1);
        ContentResolver r = getContentResolver();
        Uri to = null;
        if (folder != null) {
            values.put(MediaStore.MediaColumns.RELATIVE_PATH, folder);
            try {
                to = r.insert(MediaStore.Images.Media.EXTERNAL_CONTENT_URI, values);
            } catch (RuntimeException e) {
                // no photos allowed in there
            }
        }
        if (to == null) {
            values.put(MediaStore.MediaColumns.RELATIVE_PATH, "Pictures/Edited/");
            to = r.insert(MediaStore.Images.Media.EXTERNAL_CONTENT_URI, values);
        }
        if (to == null) return null;
        try {
            try (OutputStream o = r.openOutputStream(to)) {
                if (!out.compress(png ? Bitmap.CompressFormat.PNG : Bitmap.CompressFormat.JPEG, 95, o)) {
                    throw new IOException("compress");
                }
            }
            keepDetails(to);
            values.clear();
            values.put(MediaStore.MediaColumns.IS_PENDING, 0);
            r.update(to, values, null, null);
            return to;
        } catch (IOException | RuntimeException e) {
            r.delete(to, null, null);
            throw e;
        }
    }

    /** When, where and with what it was taken. */
    private void keepDetails(Uri to) {
        try (InputStream i = getContentResolver().openInputStream(uri);
             ParcelFileDescriptor o = getContentResolver().openFileDescriptor(to, "rw")) {
            ExifInterface a = new ExifInterface(i), b = new ExifInterface(o.getFileDescriptor());
            boolean any = false;
            for (String t : KEEP) {
                String v = a.getAttribute(t);
                if (v == null) continue;
                b.setAttribute(t, v);
                any = true;
            }
            if (any) b.saveAttributes();
        } catch (IOException | RuntimeException e) {
            android.util.Log.w("gallery", "no details", e);
        }
    }

    private static String column(Cursor q, String name) {
        int i = q.getColumnIndex(name);
        return i < 0 ? null : q.getString(i);
    }

    @Override
    public void onBackPressed() {
        if (saving) return;
        if (edit == null || cropOnly() || !edit.changed()) {
            super.onBackPressed();
            return;
        }
        new AlertDialog.Builder(this).setTitle("Discard your changes?")
                .setNegativeButton("Keep editing", null)
                .setPositiveButton("Discard", (d, w) -> finish())
                .show();
    }
}
