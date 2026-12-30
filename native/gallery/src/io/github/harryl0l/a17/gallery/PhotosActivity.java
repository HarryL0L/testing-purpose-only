package io.github.harryl0l.a17.gallery;

import android.Manifest;
import android.app.Activity;
import android.app.AlertDialog;
import android.content.ClipData;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.database.ContentObserver;
import android.graphics.Bitmap;
import android.graphics.Color;
import android.net.Uri;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.provider.MediaStore;
import android.text.format.DateUtils;
import android.view.Gravity;
import android.view.HapticFeedbackConstants;
import android.view.MotionEvent;
import android.view.ScaleGestureDetector;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.widget.AbsListView;
import android.widget.BaseAdapter;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ListView;
import android.widget.TextView;
import android.widget.Toast;
import java.util.ArrayList;
import java.util.Calendar;
import java.util.LinkedHashMap;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;

/**
 * The Gallery's main screen: all photos by day, albums, and (Viewer) one of
 * them full screen. Also the photo picker for other apps' GET_CONTENT and PICK,
 * and what opens a picture from elsewhere.
 */
public class PhotosActivity extends Activity {
    private static final int PERMISSION = 1, CROP = 2, EDIT = 3;
    private static final int TITLE = 0, HEADER = 1, ROW = 2, ALBUMS = 3;

    /** A line of the list. */
    private static final class Row {
        int kind;
        String text;
        int from, to;            // of shown (ROW) or albums (ALBUMS)
        boolean first, last;     // of its day: round corners
    }
    private static final class Album {
        long id;
        String name;
        List<Item> items = new ArrayList<>();
    }

    Thumbs thumbs;
    private Ui ui;
    private final Handler main = new Handler(Looper.getMainLooper());
    private List<Item> all = new ArrayList<>(), shown = all;
    private final List<Album> albums = new ArrayList<>();
    private final List<Row> rows = new ArrayList<>();
    private final Set<Item> chosen = new LinkedHashSet<>();
    private boolean albumsTab, loaded, selecting;
    private long albumId;
    private boolean inAlbum;
    private String albumName;
    private int columns, loads;
    private boolean picking, pickMany, images = true, videos = true, only;  // only: one file from elsewhere
    private Item open;  // to open once the list is there
    private Uri edited;  // to go to once it is in the list
    private Rows adapter;
    private ListView list;
    private FrameLayout root;
    private LinearLayout bar;
    private TextView empty;
    private Viewer viewer;
    private int insetTop, insetBottom;

    private final ContentObserver observer = new ContentObserver(main) {
        @Override public void onChange(boolean self) {
            main.removeCallbacks(reload);
            main.postDelayed(reload, 400);
        }
    };
    private final Runnable reload = this::load;

    @Override
    protected void onCreate(Bundle saved) {
        setTheme(android.R.style.Theme_DeviceDefault_DayNight);
        requestWindowFeature(android.view.Window.FEATURE_NO_TITLE);
        super.onCreate(saved);
        ui = new Ui(this, false);
        thumbs = new Thumbs(this);
        columns = getSharedPreferences("photos", MODE_PRIVATE).getInt("columns", 4);
        getWindow().setDecorFitsSystemWindows(false);
        getWindow().setStatusBarColor(0);
        getWindow().setNavigationBarColor(0);
        getWindow().setNavigationBarContrastEnforced(false);
        getWindow().getAttributes().layoutInDisplayCutoutMode =
                android.view.WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_ALWAYS;
        root = new FrameLayout(this);
        root.setBackgroundColor(ui.surface);
        list = new Grid();
        adapter = new Rows();
        list.setAdapter(adapter);
        root.addView(list, new FrameLayout.LayoutParams(-1, -1));
        empty = ui.label("", 16, 400, ui.faint);
        empty.setGravity(Gravity.CENTER);
        empty.setPadding(ui.dp(40), 0, ui.dp(40), 0);
        root.addView(empty, new FrameLayout.LayoutParams(-1, -2, Gravity.CENTER));
        bar = ui.toolbar(ui.high);
        root.addView(bar, new FrameLayout.LayoutParams(-2, -2, Gravity.BOTTOM | Gravity.CENTER_HORIZONTAL));
        root.setOnApplyWindowInsetsListener((v, in) -> {
            android.graphics.Insets i = in.getInsetsIgnoringVisibility(
                    WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
            insetTop = i.top;
            insetBottom = i.bottom;
            list.setPadding(i.left + ui.dp(8), 0, i.right + ui.dp(8), i.bottom + ui.dp(96));
            ((FrameLayout.LayoutParams) bar.getLayoutParams()).bottomMargin = i.bottom + ui.dp(12);
            bar.requestLayout();
            adapter.notifyDataSetChanged();
            return in;
        });
        setContentView(root);
        systemBars(!ui.dark);
        read(getIntent());
        if (saved != null) {
            albumsTab = saved.getBoolean("albums");
            inAlbum = saved.getBoolean("inAlbum");
            albumId = saved.getLong("album");
            Uri u = saved.getParcelable("open");
            if (u != null && !only) open = Item.of(this, u, saved.getString("mime"));
        }
        showBar();
        getContentResolver().registerContentObserver(MediaStore.Files.getContentUri("external"), true, observer);
        List<String> ask = new ArrayList<>();
        for (String p : new String[] {Manifest.permission.READ_EXTERNAL_STORAGE,
                Manifest.permission.WRITE_EXTERNAL_STORAGE}) {
            if (checkSelfPermission(p) != PackageManager.PERMISSION_GRANTED) ask.add(p);
        }
        // A file another app opens here comes with its own permission
        if (only && open.id == 0) show(java.util.Collections.singletonList(open), 0);
        if (ask.isEmpty()) load();
        else if (saved == null && !only) requestPermissions(ask.toArray(new String[0]), PERMISSION);
        else if (!only) denied();
    }

    private void read(Intent i) {
        String act = i.getAction(), type = i.getType();
        picking = Intent.ACTION_GET_CONTENT.equals(act) || Intent.ACTION_PICK.equals(act);
        if (picking) {
            if (type == null && i.getData() != null) type = getContentResolver().getType(i.getData());
            if (type == null) type = "*/*";
            boolean image = type.startsWith("image/") || type.endsWith("/image");
            boolean video = type.startsWith("video/") || type.endsWith("/video");
            String[] more = i.getStringArrayExtra(Intent.EXTRA_MIME_TYPES);
            if (more != null) {
                image = video = false;
                for (String m : more) {
                    image |= m.startsWith("image/");
                    video |= m.startsWith("video/");
                }
            }
            if (image || video) {
                images = image;
                videos = video;
            }
            pickMany = i.getBooleanExtra(Intent.EXTRA_ALLOW_MULTIPLE, false) && i.getStringExtra("crop") == null;
            return;
        }
        Uri u = i.getData();
        if (u == null || type != null && type.startsWith("vnd.android.cursor.dir")) return;
        String t = type != null ? type : getContentResolver().getType(u);
        if (t != null && t.startsWith("vnd.android.cursor.dir")) return;
        open = Item.of(this, u, t);
        // the camera shows its last photo with the others beside it; a file from elsewhere is alone
        only = true;
        if ("media".equals(u.getAuthority())) {
            try {
                long id = android.content.ContentUris.parseId(u);
                open.uri = android.content.ContentUris.withAppendedId(open.video
                        ? MediaStore.Video.Media.EXTERNAL_CONTENT_URI
                        : MediaStore.Images.Media.EXTERNAL_CONTENT_URI, id);
                open.id = checkSelfPermission(Manifest.permission.READ_EXTERNAL_STORAGE)
                        == PackageManager.PERMISSION_GRANTED ? id : 0;
            } catch (RuntimeException e) {
                // not one of its rows
            }
        }
    }

    @Override
    protected void onNewIntent(Intent i) {
        super.onNewIntent(i);
        if (Intent.ACTION_MAIN.equals(i.getAction()) || i.getAction() == null && i.getData() == null) return;
        setIntent(i);
        recreate();
    }

    @Override
    public void onRequestPermissionsResult(int code, String[] p, int[] result) {
        for (int k = 0; k < result.length; k++) {
            if (result[k] != PackageManager.PERMISSION_GRANTED
                    && p[k].equals(Manifest.permission.READ_EXTERNAL_STORAGE)) {
                denied();
                return;
            }
        }
        load();
    }

    private void denied() {
        empty.setText("Gallery needs access to your photos and videos.\n\nTap here to allow it in Settings.");
        empty.setOnClickListener(v -> startActivity(new Intent(
                android.provider.Settings.ACTION_APPLICATION_DETAILS_SETTINGS,
                Uri.fromParts("package", getPackageName(), null))));
    }

    @Override
    protected void onResume() {
        super.onResume();
        if (!loaded && checkSelfPermission(Manifest.permission.READ_EXTERNAL_STORAGE)
                == PackageManager.PERMISSION_GRANTED) load();
    }

    @Override
    protected void onPause() {
        if (viewer != null) viewer.pause();
        super.onPause();
    }

    @Override
    protected void onSaveInstanceState(Bundle out) {
        super.onSaveInstanceState(out);
        out.putBoolean("albums", albumsTab);
        out.putBoolean("inAlbum", inAlbum);
        out.putLong("album", albumId);
        if (viewer != null) {
            out.putParcelable("open", viewer.item().uri);
            out.putString("mime", viewer.item().mime);
        }
    }

    @Override
    protected void onDestroy() {
        getContentResolver().unregisterContentObserver(observer);
        main.removeCallbacksAndMessages(null);
        if (viewer != null) viewer.close();
        thumbs.close();
        super.onDestroy();
    }

    private void systemBars(boolean light) {
        int m = WindowInsetsController.APPEARANCE_LIGHT_STATUS_BARS
                | WindowInsetsController.APPEARANCE_LIGHT_NAVIGATION_BARS;
        root.post(() -> {
            WindowInsetsController c = getWindow().getInsetsController();
            if (c != null) c.setSystemBarsAppearance(light ? m : 0, m);
        });
    }

    // --- the list

    private void load() {
        if (only && open != null && open.id == 0) return;
        int n = ++loads;
        new Thread(() -> {
            List<Item> l;
            try {
                l = Item.load(this, images, videos);
            } catch (RuntimeException e) {
                android.util.Log.e("gallery", "MediaStore", e);
                l = new ArrayList<>();
            }
            List<Item> got = l;
            main.post(() -> {
                if (n == loads && !isDestroyed()) set(got);
            });
        }, "gallery-load").start();
    }

    private void set(List<Item> l) {
        loaded = true;
        all = l;
        chosen.retainAll(new java.util.HashSet<>(l));
        Map<Long, Album> by = new LinkedHashMap<>();
        for (Item i : l) {
            Album a = by.get(i.albumId);
            if (a == null) {
                by.put(i.albumId, a = new Album());
                a.id = i.albumId;
                a.name = i.album;
            }
            a.items.add(i);
        }
        albums.clear();
        albums.addAll(by.values());
        if (inAlbum && !by.containsKey(albumId)) inAlbum = false;
        rebuild();
        if (selecting && chosen.isEmpty()) select(false);
        if (viewer != null) {
            if (!viewer.update(only && viewer.item().id == 0 ? java.util.Collections.singletonList(viewer.item())
                    : shown)) closeViewer();
            for (int i = 0; edited != null && viewer != null && i < shown.size(); i++) {
                if (!shown.get(i).uri.equals(edited)) continue;
                edited = null;
                viewer.go(shown, i);
            }
        } else if (open != null) {
            int at = shown.indexOf(open);
            if (at < 0) {
                inAlbum = false;
                rebuild();
                at = shown.indexOf(open);
            }
            Item o = open;
            open = null;
            if (at >= 0) show(shown, at);
            else show(java.util.Collections.singletonList(o), 0);
        }
    }

    private void rebuild() {
        shown = all;
        if (inAlbum) for (Album a : albums) if (a.id == albumId) {
            shown = a.items;
            albumName = a.name;
        }
        rows.clear();
        Row t = new Row();
        t.kind = TITLE;
        t.text = inAlbum ? albumName : albumsTab ? "Albums"
                : picking ? (pickMany ? "Choose photos" : images ? "Choose a photo" : "Choose a video") : "Photos";
        rows.add(t);
        if (albumsTab && !inAlbum) {
            for (int i = 0; i < albums.size(); i += 2) {
                Row r = new Row();
                r.kind = ALBUMS;
                r.from = i;
                r.to = Math.min(i + 2, albums.size());
                rows.add(r);
            }
        } else {
            Calendar c = Calendar.getInstance();
            for (int i = 0; i < shown.size(); ) {
                int day = day(c, shown.get(i).time), end = i;
                while (end < shown.size() && day(c, shown.get(end).time) == day) end++;
                Row h = new Row();
                h.kind = HEADER;
                h.text = dayName(shown.get(i).time);
                h.from = i;
                h.to = end;
                rows.add(h);
                for (int k = i; k < end; k += columns) {
                    Row r = new Row();
                    r.kind = ROW;
                    r.from = k;
                    r.to = Math.min(k + columns, end);
                    r.first = k == i;
                    r.last = r.to == end;
                    rows.add(r);
                }
                i = end;
            }
        }
        adapter.notifyDataSetChanged();
        list.setFastScrollEnabled(rows.size() > 40);
        empty.setOnClickListener(null);
        empty.setClickable(false);
        empty.setText(all.isEmpty() && loaded ? "No photos or videos yet.\n\nPictures you take, download or import"
                + " show up here." : "");
    }

    private static int day(Calendar c, long t) {
        c.setTimeInMillis(t);
        return c.get(Calendar.YEAR) * 1000 + c.get(Calendar.DAY_OF_YEAR);
    }

    private String dayName(long t) {
        if (DateUtils.isToday(t)) return "Today";
        if (DateUtils.isToday(t + DateUtils.DAY_IN_MILLIS)) return "Yesterday";
        return DateUtils.formatDateTime(this, t, DateUtils.FORMAT_SHOW_DATE | DateUtils.FORMAT_SHOW_WEEKDAY
                | DateUtils.FORMAT_ABBREV_ALL);
    }

    /** Two fingers change the number of columns. */
    private final class Grid extends ListView {
        private boolean pinching;
        private float by = 1;
        private final ScaleGestureDetector pinch = new ScaleGestureDetector(PhotosActivity.this,
                new ScaleGestureDetector.SimpleOnScaleGestureListener() {
            @Override public boolean onScaleBegin(ScaleGestureDetector d) {
                by = 1;
                return !albumsTab || inAlbum;
            }
            @Override public boolean onScale(ScaleGestureDetector d) {
                by *= d.getScaleFactor();
                if (by > 1.25f && columns > 2) columns(columns - 1);
                else if (by < .8f && columns < 7) columns(columns + 1);
                else return true;
                by = 1;
                return true;
            }
        });

        Grid() {
            super(PhotosActivity.this);
            setDivider(null);
            setSelector(new android.graphics.drawable.ColorDrawable(0));
            setClipToPadding(false);
            setVerticalScrollBarEnabled(false);
        }

        @Override public boolean dispatchTouchEvent(MotionEvent e) {
            pinch.onTouchEvent(e);
            int a = e.getActionMasked();
            if (a == MotionEvent.ACTION_DOWN) pinching = false;
            if (e.getPointerCount() > 1 && !pinching) {
                pinching = true;
                MotionEvent c = MotionEvent.obtain(e);
                c.setAction(MotionEvent.ACTION_CANCEL);
                super.dispatchTouchEvent(c);
                c.recycle();
            }
            return pinching || super.dispatchTouchEvent(e);
        }
    }

    private void columns(int n) {
        // Stay at the same photo
        Row r = rows.isEmpty() ? null : rows.get(Math.min(rows.size() - 1, list.getFirstVisiblePosition()));
        int at = r == null || r.kind == TITLE ? -1 : r.from;
        columns = n;
        getSharedPreferences("photos", MODE_PRIVATE).edit().putInt("columns", n).apply();
        rebuild();
        list.performHapticFeedback(HapticFeedbackConstants.CLOCK_TICK);
        if (at < 0) return;
        for (int i = 0; i < rows.size(); i++) {
            if (rows.get(i).kind == ROW && at < rows.get(i).to) {
                list.setSelection(i);
                break;
            }
        }
    }

    private final class Rows extends BaseAdapter {
        @Override public int getCount() { return rows.size(); }
        @Override public Object getItem(int i) { return rows.get(i); }
        @Override public long getItemId(int i) { return i; }
        @Override public int getViewTypeCount() { return 4 + 8; }
        @Override public int getItemViewType(int i) {
            return rows.get(i).kind == ROW ? 4 + columns : rows.get(i).kind;
        }
        @Override public boolean areAllItemsEnabled() { return false; }
        @Override public boolean isEnabled(int i) { return false; }

        @Override public View getView(int pos, View v, ViewGroup parent) {
            Row r = rows.get(pos);
            switch (r.kind) {
                case TITLE: {
                    TextView t = v != null ? (TextView) v : ui.label("", 40, 700, ui.text);
                    t.setPadding(ui.dp(12), insetTop + ui.dp(32), ui.dp(12), ui.dp(8));
                    t.setText(r.text);
                    return t;
                }
                case HEADER: {
                    TextView t = v != null ? (TextView) v : ui.label("", 15, 600, ui.faint);
                    t.setPadding(ui.dp(12), ui.dp(16), ui.dp(12), ui.dp(8));
                    t.setText(r.text);
                    t.setOnClickListener(!selecting ? null : x -> {
                        List<Item> day = new ArrayList<>(shown.subList(r.from, Math.min(r.to, shown.size())));
                        if (chosen.containsAll(day)) chosen.removeAll(day);
                        else chosen.addAll(day);
                        chosenChanged();
                    });
                    t.setClickable(selecting);
                    return t;
                }
                case ALBUMS: return albumsRow(r, (LinearLayout) v);
                default: return photosRow(r, (LinearLayout) v);
            }
        }

        private LinearLayout.LayoutParams cell(int i, int n, int gap) {
            LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(0, -2, 1);
            // the same width for each: the gaps shared out
            lp.leftMargin = gap * i / n;
            lp.rightMargin = gap - gap * (i + 1) / n;
            return lp;
        }

        private View photosRow(Row r, LinearLayout v) {
            int n = columns, gap = ui.dp(3);
            if (v == null) {
                v = new LinearLayout(PhotosActivity.this);
                v.setPadding(0, 0, 0, gap);
                for (int i = 0; i < n; i++) {
                    Cell c = new Cell(ui, thumbs);
                    c.setOnClickListener(x -> tap((Cell) x));
                    c.setOnLongClickListener(x -> hold((Cell) x));
                    v.addView(c, cell(i, n, gap));
                }
            }
            float big = ui.dp(20), small = ui.dp(4);
            for (int i = 0; i < n; i++) {
                int at = r.from + i;
                boolean left = i == 0, right = at == r.to - 1;
                Cell c = (Cell) v.getChildAt(i);
                Item it = at < r.to ? shown.get(at) : null;
                boolean same = c.item == it;
                c.set(it, r.first && left ? big : small, r.first && right ? big : small,
                        r.last && right ? big : small, r.last && left ? big : small);
                c.choose(selecting, it != null && chosen.contains(it), same);
            }
            return v;
        }

        private View albumsRow(Row r, LinearLayout v) {
            if (v == null) {
                v = new LinearLayout(PhotosActivity.this);
                v.setPadding(ui.dp(4), ui.dp(4), ui.dp(4), ui.dp(12));
                for (int i = 0; i < 2; i++) {
                    LinearLayout card = new LinearLayout(PhotosActivity.this);
                    card.setOrientation(LinearLayout.VERTICAL);
                    card.addView(new Cell(ui, thumbs), new LinearLayout.LayoutParams(-1, -2));
                    TextView name = ui.label("", 16, 600, ui.text), count = ui.label("", 13, 400, ui.faint);
                    name.setSingleLine();
                    name.setEllipsize(android.text.TextUtils.TruncateAt.END);
                    name.setPadding(ui.dp(8), ui.dp(8), ui.dp(8), 0);
                    count.setPadding(ui.dp(8), 0, ui.dp(8), 0);
                    card.addView(name);
                    card.addView(count);
                    v.addView(card, cell(i, 2, ui.dp(12)));
                }
            }
            for (int i = 0; i < 2; i++) {
                LinearLayout card = (LinearLayout) v.getChildAt(i);
                boolean has = r.from + i < r.to;
                card.setVisibility(has ? View.VISIBLE : View.INVISIBLE);
                Cell c = (Cell) card.getChildAt(0);
                float k = ui.dp(28);
                if (!has) {
                    c.set(null, k, k, k, k);
                    continue;
                }
                Album a = albums.get(r.from + i);
                c.set(a.items.get(0), k, k, k, k);
                ((TextView) card.getChildAt(1)).setText(a.name);
                ((TextView) card.getChildAt(2)).setText(a.items.size() == 1 ? "1 item" : a.items.size() + " items");
                View.OnClickListener l = x -> {
                    inAlbum = true;
                    albumId = a.id;
                    rebuild();
                    list.setSelection(0);
                    showBar();
                };
                card.setOnClickListener(l);
                c.setOnClickListener(l);
            }
            return v;
        }
    }

    // --- choosing

    private void tap(Cell c) {
        if (c.item == null) return;
        if (selecting) {
            if (!chosen.remove(c.item)) chosen.add(c.item);
            chosenChanged();
        } else if (picking) {
            picked(java.util.Collections.singletonList(c.item));
        } else {
            show(shown, shown.indexOf(c.item));
        }
    }

    private boolean hold(Cell c) {
        if (c.item == null || picking && !pickMany) return false;
        chosen.add(c.item);
        select(true);
        return true;
    }

    private void chosenChanged() {
        if (chosen.isEmpty()) {
            select(false);
        } else {
            adapter.notifyDataSetChanged();
            showBar();
        }
    }

    private void select(boolean on) {
        selecting = on;
        if (!on) chosen.clear();
        adapter.notifyDataSetChanged();
        showBar();
    }

    // The floating toolbar: Photos | Albums, or what to do with those chosen.
    private void showBar() {
        android.transition.TransitionManager.beginDelayedTransition(root, new android.transition.AutoTransition()
                .setDuration(150).addTarget(bar));
        bar.removeAllViews();
        if (selecting) {
            bar.addView(ui.button(Ui.CLOSE, "Cancel", ui.text, 0, v -> select(false)));
            TextView n = ui.label(String.valueOf(chosen.size()), 18, 600, ui.text);
            n.setPadding(ui.dp(4), 0, ui.dp(20), 0);
            n.setContentDescription(chosen.size() + " selected");
            bar.addView(n);
            if (picking) {
                TextView done = ui.label("Done", 15, 600, ui.onPrimary);
                done.setGravity(Gravity.CENTER);
                done.setPadding(ui.dp(24), 0, ui.dp(24), 0);
                done.setBackground(ui.shape(ui.primary, -1, ui.onPrimary));
                done.setOnClickListener(v -> picked(new ArrayList<>(chosen)));
                bar.addView(done, new LinearLayout.LayoutParams(-2, ui.dp(48)));
                return;
            }
            bar.addView(ui.button(Ui.SHARE, "Share", ui.onContainer, ui.container,
                    v -> share(new ArrayList<>(chosen))));
            bar.addView(ui.button(Ui.DELETE, "Delete", ui.text, 0,
                    v -> delete(new ArrayList<>(chosen), () -> select(false))));
            return;
        }
        bar.addView(tab(Ui.PHOTO, "Photos", !albumsTab, false));
        bar.addView(tab(Ui.ALBUMS, "Albums", albumsTab, true));
    }

    private View tab(String icon, String name, boolean on, boolean toAlbums) {
        LinearLayout t = new LinearLayout(this);
        t.setGravity(Gravity.CENTER);
        t.setPadding(ui.dp(20), 0, ui.dp(22), 0);
        int color = on ? ui.onPrimary : ui.faint;
        ImageView i = new ImageView(this);
        i.setImageDrawable(new Ui.Icon(icon, color, ui.dp(22)));
        t.addView(i);
        TextView l = ui.label(name, 15, 600, color);
        l.setPadding(ui.dp(8), 0, 0, 0);
        t.addView(l);
        t.setBackground(ui.shape(on ? ui.primary : 0, -1, color));
        t.setContentDescription(name);
        t.setSelected(on);
        t.setLayoutParams(new LinearLayout.LayoutParams(-2, ui.dp(48)));
        t.setOnClickListener(v -> {
            if (on && !inAlbum) {
                list.smoothScrollToPosition(0);
                return;
            }
            albumsTab = toAlbums;
            inAlbum = false;
            rebuild();
            list.setSelection(0);
            showBar();
        });
        return t;
    }

    // --- doing

    private void picked(List<Item> l) {
        Intent in = getIntent();
        Uri u = l.get(0).uri;
        if (in.getStringExtra("crop") != null) {
            Intent crop = new Intent("com.android.camera.action.CROP")
                    .setClassName(this, "com.android.gallery3d.filtershow.crop.CropActivity")
                    .setDataAndType(u, l.get(0).mime)
                    .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
            if (in.getExtras() != null) crop.putExtras(in.getExtras());
            if (in.getParcelableExtra(MediaStore.EXTRA_OUTPUT) == null) crop.putExtra("return-data", true);
            startActivityForResult(crop, CROP);
            return;
        }
        Intent r = new Intent().setDataAndType(u, l.get(0).mime).addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
        if (pickMany) {
            ClipData c = ClipData.newRawUri(null, u);
            for (Item i : l.subList(1, l.size())) c.addItem(new ClipData.Item(i.uri));
            r.setClipData(c);
        }
        setResult(RESULT_OK, r);
        finish();
    }

    @Override
    protected void onActivityResult(int code, int result, Intent data) {
        if (code == CROP && result == RESULT_OK) {
            setResult(RESULT_OK, data);
            finish();
        }
        if (code == EDIT && result == RESULT_OK && data != null) {
            edited = data.getData();
            load();
        }
    }

    void edit(Intent i) { startActivityForResult(i, EDIT); }

    void share(List<Item> l) {
        boolean image = false, video = false;
        ArrayList<Uri> uris = new ArrayList<>();
        for (Item i : l) {
            image |= !i.video;
            video |= i.video;
            uris.add(i.uri);
        }
        Intent s = new Intent(l.size() == 1 ? Intent.ACTION_SEND : Intent.ACTION_SEND_MULTIPLE)
                .setType(l.size() == 1 ? l.get(0).mime : image && video ? "*/*" : video ? "video/*" : "image/*")
                .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
        if (l.size() == 1) s.putExtra(Intent.EXTRA_STREAM, uris.get(0));
        else s.putParcelableArrayListExtra(Intent.EXTRA_STREAM, uris);
        ClipData c = ClipData.newRawUri(null, uris.get(0));
        for (Uri u : uris.subList(1, uris.size())) c.addItem(new ClipData.Item(u));
        s.setClipData(c);
        try {
            startActivity(Intent.createChooser(s, null));
        } catch (RuntimeException e) {  // thousands of them: too large an intent
            Toast.makeText(this, "Too many to share at once", Toast.LENGTH_LONG).show();
        }
    }

    void delete(List<Item> l, Runnable then) {
        String what = l.size() == 1 ? (l.get(0).video ? "this video" : "this photo") : l.size() + " items";
        new AlertDialog.Builder(this).setTitle("Delete " + what + "?")
                .setMessage("This can't be undone.")
                .setNegativeButton("Cancel", null)
                .setPositiveButton("Delete", (d, w) -> new Thread(() -> {
                    int failed = 0;
                    for (Item i : l) {
                        try {
                            if (getContentResolver().delete(i.uri, null, null) == 0) failed++;
                        } catch (RuntimeException e) {
                            android.util.Log.w("gallery", "can't delete " + i.uri, e);
                            failed++;
                        }
                    }
                    int n = failed;
                    main.post(() -> {
                        if (isDestroyed()) return;
                        if (n > 0) Toast.makeText(this, n == 1 ? "1 file couldn't be deleted"
                                : n + " files couldn't be deleted", Toast.LENGTH_LONG).show();
                        if (then != null) then.run();
                        load();
                    });
                }, "gallery-delete").start())
                .show();
    }

    // --- one of them, full screen

    private void show(List<Item> items, int at) {
        if (at < 0 || viewer != null) return;
        open = null;
        viewer = new Viewer(this, items, at);
        viewer.setElevation(ui.dp(12));
        root.addView(viewer, new FrameLayout.LayoutParams(-1, -1));
        viewer.requestApplyInsets();
        systemBars(false);
    }

    void closeViewer() {
        if (viewer == null) return;
        Viewer v = viewer;
        if (only) {
            finish();
            return;
        }
        viewer = null;
        v.close();
        systemBars(!ui.dark);
        // the grid where the viewer ended
        int at = shown.indexOf(v.item());
        for (int i = 0; at >= 0 && i < rows.size(); i++) {
            Row r = rows.get(i);
            if (r.kind == ROW && at >= r.from && at < r.to) {
                if (i <= list.getFirstVisiblePosition() || i >= list.getLastVisiblePosition()) {
                    list.setSelectionFromTop(i, root.getHeight() / 3);
                }
                break;
            }
        }
        v.animate().alpha(0).scaleX(.94f).scaleY(.94f).setDuration(160).withEndAction(() -> root.removeView(v));
    }

    @Override
    public void onBackPressed() {
        if (viewer != null) {
            closeViewer();
        } else if (selecting) {
            select(false);
        } else if (inAlbum) {
            inAlbum = false;
            rebuild();
            showBar();
        } else if (albumsTab) {
            albumsTab = false;
            rebuild();
            showBar();
        } else {
            super.onBackPressed();
        }
    }
}
