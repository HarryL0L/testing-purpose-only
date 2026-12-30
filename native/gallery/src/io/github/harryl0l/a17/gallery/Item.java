package io.github.harryl0l.a17.gallery;

import android.content.ContentUris;
import android.content.Context;
import android.database.Cursor;
import android.net.Uri;
import android.os.Bundle;
import android.provider.MediaStore;
import android.provider.MediaStore.Files.FileColumns;
import java.util.ArrayList;
import java.util.List;

/** A photo or video. */
final class Item {
    long id;  // MediaStore's, or 0: some other app's
    Uri uri;
    String mime = "", name = "", album = "", path;
    long albumId, time, size, duration;
    int width, height;
    boolean video;

    static Item of(Context c, Uri uri, String mime) {
        Item i = new Item();
        i.uri = uri;
        if (mime == null) mime = c.getContentResolver().getType(uri);
        i.mime = mime == null ? "image/*" : mime;
        i.video = i.mime.startsWith("video/");
        i.name = uri.getLastPathSegment() == null ? "" : uri.getLastPathSegment();
        if ("file".equals(uri.getScheme())) i.path = uri.getPath();
        return i;
    }

    /** All of them, newest first. */
    static List<Item> load(Context c, boolean images, boolean videos) {
        List<Item> out = new ArrayList<>();
        String where = FileColumns.MEDIA_TYPE + " IN ("
                + (images ? FileColumns.MEDIA_TYPE_IMAGE : -1) + ","
                + (videos ? FileColumns.MEDIA_TYPE_VIDEO : -1) + ")";
        String[] cols = {FileColumns._ID, FileColumns.MEDIA_TYPE, FileColumns.MIME_TYPE,
                FileColumns.DISPLAY_NAME, FileColumns.BUCKET_ID, FileColumns.BUCKET_DISPLAY_NAME,
                FileColumns.DATE_TAKEN, FileColumns.DATE_MODIFIED, FileColumns.SIZE,
                FileColumns.DURATION, FileColumns.WIDTH, FileColumns.HEIGHT, FileColumns.DATA};
        Uri files = MediaStore.Files.getContentUri(MediaStore.VOLUME_EXTERNAL);
        Bundle args = new Bundle();
        args.putString(android.content.ContentResolver.QUERY_ARG_SQL_SELECTION, where);
        try (Cursor q = c.getContentResolver().query(files, cols, args, null)) {
            while (q != null && q.moveToNext()) {
                Item i = new Item();
                i.id = q.getLong(0);
                i.video = q.getInt(1) == FileColumns.MEDIA_TYPE_VIDEO;
                i.uri = ContentUris.withAppendedId(i.video ? MediaStore.Video.Media.EXTERNAL_CONTENT_URI
                        : MediaStore.Images.Media.EXTERNAL_CONTENT_URI, i.id);
                i.mime = text(q, 2, i.video ? "video/*" : "image/*");
                i.name = text(q, 3, "");
                i.albumId = q.getLong(4);
                i.album = text(q, 5, "Internal storage");
                i.time = q.getLong(6) > 0 ? q.getLong(6) : q.getLong(7) * 1000;
                i.size = q.getLong(8);
                i.duration = q.getLong(9);
                i.width = q.getInt(10);
                i.height = q.getInt(11);
                i.path = q.getString(12);
                out.add(i);
            }
        }
        out.sort((a, b) -> a.time != b.time ? Long.compare(b.time, a.time) : Long.compare(b.id, a.id));
        return out;
    }

    private static String text(Cursor q, int col, String none) {
        String s = q.getString(col);
        return s == null || s.isEmpty() ? none : s;
    }

    static String clock(long ms) {
        long s = ms / 1000;
        return s >= 3600 ? android.text.format.DateUtils.formatElapsedTime(s)
                : String.format(java.util.Locale.getDefault(), "%d:%02d", s / 60, s % 60);
    }

    @Override public boolean equals(Object o) { return o instanceof Item && ((Item) o).uri.equals(uri); }
    @Override public int hashCode() { return uri.hashCode(); }
}
