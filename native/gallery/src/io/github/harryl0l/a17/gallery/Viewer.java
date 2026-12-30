package io.github.harryl0l.a17.gallery;

import android.app.AlertDialog;
import android.content.ActivityNotFoundException;
import android.content.Intent;
import android.graphics.Color;
import android.text.format.DateUtils;
import android.text.format.Formatter;
import android.view.Gravity;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.PopupMenu;
import android.widget.TextView;
import android.widget.Toast;
import java.util.Collections;
import java.util.List;

/** One photo or video, full screen, over the grid. */
final class Viewer extends FrameLayout implements Pager.Listener {
    private final PhotosActivity a;
    private final Ui ui;
    private final Pager pager;
    private final LinearLayout top, bottom;
    private final TextView title, sub, error;
    private final ImageView play, edit, delete;
    private Player player;
    private boolean bars = true;

    Viewer(PhotosActivity a, List<Item> items, int index) {
        super(a);
        this.a = a;
        ui = new Ui(a, true);  // dark round photos, whatever the theme
        setBackgroundColor(Color.BLACK);
        pager = new Pager(ui, a.thumbs, items, index, this);
        addView(pager, new LayoutParams(-1, -1));
        error = ui.label("", 16, 400, ui.faint);
        addView(error, new LayoutParams(-2, -2, Gravity.CENTER));
        play = ui.button(Ui.PLAY, "Play", ui.onPrimary, ui.primary, v -> play());
        play.setImageDrawable(new Ui.Icon(Ui.PLAY, ui.onPrimary, ui.dp(40)));
        play.setElevation(ui.dp(3));
        addView(play, new LayoutParams(ui.dp(104), ui.dp(80), Gravity.CENTER));

        top = new LinearLayout(a);
        top.setGravity(Gravity.CENTER_VERTICAL);
        top.addView(ui.button(Ui.BACK, "Back", ui.text, ui.high, v -> a.closeViewer()));
        LinearLayout names = new LinearLayout(a);
        names.setOrientation(LinearLayout.VERTICAL);
        names.setPadding(ui.dp(16), 0, ui.dp(16), 0);
        title = ui.label("", 17, 600, ui.text);
        sub = ui.label("", 13, 400, ui.faint);
        for (TextView t : new TextView[] {title, sub}) {
            t.setSingleLine();
            t.setEllipsize(android.text.TextUtils.TruncateAt.END);
            t.setShadowLayer(ui.dp(4), 0, 0, 0xcc000000);
            names.addView(t);
        }
        top.addView(names, new LinearLayout.LayoutParams(0, -2, 1));
        addView(top, new LayoutParams(-1, -2, Gravity.TOP));

        bottom = new LinearLayout(a);
        bottom.setOrientation(LinearLayout.VERTICAL);
        bottom.setGravity(Gravity.CENTER_HORIZONTAL);
        LinearLayout bar = ui.toolbar(ui.high);
        bar.addView(ui.button(Ui.SHARE, "Share", ui.text, 0, v -> a.share(Collections.singletonList(item()))));
        edit = ui.button(Ui.EDIT, "Edit", ui.onContainer, ui.container, v -> edit());
        LinearLayout.LayoutParams ep = new LinearLayout.LayoutParams(ui.dp(72), ui.dp(48));
        ep.setMargins(ui.dp(8), 0, ui.dp(8), 0);
        bar.addView(edit, ep);
        delete = ui.button(Ui.DELETE, "Delete", ui.text, 0,
                v -> a.delete(Collections.singletonList(item()), null));
        bar.addView(delete);
        bar.addView(ui.button(Ui.MORE, "More", ui.text, 0, this::more));
        bottom.addView(bar, new LinearLayout.LayoutParams(-2, -2));
        addView(bottom, new LayoutParams(-1, -2, Gravity.BOTTOM));
        setOnApplyWindowInsetsListener((v, in) -> {
            android.graphics.Insets i = in.getInsetsIgnoringVisibility(
                    WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
            top.setPadding(i.left + ui.dp(12), i.top + ui.dp(8), i.right + ui.dp(12), 0);
            bottom.setPadding(i.left + ui.dp(12), 0, i.right + ui.dp(12), i.bottom + ui.dp(12));
            return in;
        });
        onPage(index);
        setAlpha(0);
        setScaleX(.94f);
        setScaleY(.94f);
        animate().alpha(1).scaleX(1).scaleY(1).setDuration(200);
    }

    Item item() { return pager.item(); }

    /** The list has changed; false: nothing left to show. */
    boolean update(List<Item> items) {
        if (items.isEmpty()) return false;
        int at = items.indexOf(item());
        if (at < 0) stopVideo();
        pager.setItems(items, at >= 0 ? at : pager.index());
        return true;
    }

    void go(List<Item> items, int index) { pager.setItems(items, index); }

    @Override public void onPage(int index) {
        Item i = item();
        if (player != null) stopVideo();
        title.setText(i.time > 0 ? DateUtils.formatDateTime(a, i.time, DateUtils.FORMAT_SHOW_DATE
                | DateUtils.FORMAT_SHOW_WEEKDAY | DateUtils.FORMAT_ABBREV_ALL) : i.name);
        sub.setText(i.time > 0 ? DateUtils.formatDateTime(a, i.time, DateUtils.FORMAT_SHOW_TIME) : "");
        sub.setVisibility(i.time > 0 ? VISIBLE : GONE);
        error.setText("");
        play.setVisibility(i.video ? VISIBLE : GONE);
        play.setAlpha(1f);
        edit.setVisibility(!i.video || i.path != null ? VISIBLE : GONE);
        delete.setVisibility(i.id != 0 ? VISIBLE : GONE);
    }

    @Override public void onTap() {
        if (!item().video && pager.failed()) error.setText("This file can't be shown");
        showBars(!bars);
    }

    private void showBars(boolean on) {
        bars = on;
        for (View v : new View[] {top, bottom}) {
            v.animate().cancel();
            if (on) v.setVisibility(VISIBLE);
            v.animate().alpha(on ? 1 : 0).translationY(on ? 0 : v == top ? -ui.dp(24) : ui.dp(24)).setDuration(180)
                    .withEndAction(on ? null : () -> v.setVisibility(INVISIBLE));
        }
        WindowInsetsController c = a.getWindow().getInsetsController();
        if (c == null) return;
        c.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
        if (on) c.show(WindowInsets.Type.systemBars());
        else c.hide(WindowInsets.Type.systemBars());
    }

    @Override public void onPull(float amount) {
        setBackgroundColor(Color.argb(Math.round(255 * (1 - amount * .8f)), 0, 0, 0));
        top.setAlpha(bars ? 1 - amount : 0);
        bottom.setAlpha(bars ? 1 - amount : 0);
        play.setAlpha(1 - amount);
        if (player != null && amount > 0) stopVideo();
    }

    @Override public void onClose() { a.closeViewer(); }

    private void play() {
        play.setVisibility(GONE);
        player = new Player(ui, item(), () -> {
            stopVideo();
            play.setVisibility(GONE);
            error.setText("This video can't be played");
        });
        addView(player.view, 1);
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(-1, -2);
        lp.bottomMargin = ui.dp(12);
        bottom.addView(player.controls, 0, lp);
    }

    private void stopVideo() {
        if (player == null) return;
        Player p = player;
        player = null;
        p.release();
        removeView(p.view);
        bottom.removeView(p.controls);
        play.setVisibility(item().video ? VISIBLE : GONE);
    }

    void pause() { if (player != null) player.pause(); }

    void close() {
        stopVideo();
        pager.close();
        showBars(true);
    }

    private void edit() {
        Item i = item();
        pause();
        Intent e = new Intent().addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
        if (i.video) {
            e.setClassName(a, "com.android.gallery3d.app.TrimVideo").setData(i.uri)
                    .putExtra("media-item-path", i.path);
        } else {
            a.edit(e.setClassName(a, "com.android.gallery3d.filtershow.FilterShowActivity")
                    .setAction(Intent.ACTION_EDIT).setDataAndType(i.uri, i.mime));
            return;
        }
        start(e);
    }

    private void start(Intent i) {
        try {
            a.startActivity(i);
        } catch (ActivityNotFoundException | SecurityException e) {
            Toast.makeText(a, "No app can do this", Toast.LENGTH_SHORT).show();
        }
    }

    private void more(View v) {
        PopupMenu m = new PopupMenu(a, v);
        m.getMenu().add("Details").setOnMenuItemClickListener(x -> { details(); return true; });
        if (!item().video) m.getMenu().add("Use as…").setOnMenuItemClickListener(x -> {
            start(Intent.createChooser(new Intent(Intent.ACTION_ATTACH_DATA)
                    .setDataAndType(item().uri, item().mime).putExtra("mimeType", item().mime)
                    .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION), "Use as"));
            return true;
        });
        m.getMenu().add("Open with…").setOnMenuItemClickListener(x -> {
            start(Intent.createChooser(new Intent(Intent.ACTION_VIEW).setDataAndType(item().uri, item().mime)
                    .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION), "Open with"));
            return true;
        });
        m.show();
    }

    private void details() {
        Item i = item();
        StringBuilder s = new StringBuilder(i.name);
        if (i.time > 0) s.append("\n\n").append(DateUtils.formatDateTime(a, i.time, DateUtils.FORMAT_SHOW_DATE
                | DateUtils.FORMAT_SHOW_YEAR | DateUtils.FORMAT_SHOW_WEEKDAY | DateUtils.FORMAT_SHOW_TIME));
        if (i.width > 0) s.append("\n\n").append(i.width).append(" × ").append(i.height);
        if (i.size > 0) s.append(i.width > 0 ? "  ·  " : "\n\n").append(Formatter.formatFileSize(a, i.size));
        if (i.video && i.duration > 0) s.append("  ·  ").append(Item.clock(i.duration));
        if (i.path != null) s.append("\n\n").append(i.path);
        new AlertDialog.Builder(a).setTitle("Details").setMessage(s).setPositiveButton("Close", null).show();
    }
}
