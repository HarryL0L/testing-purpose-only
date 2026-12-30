package com.android.gallery3d.filtershow.crop;

/** In place of the image's own, for apps that want a part of a photo (com.android.camera.action.CROP). */
public final class CropActivity extends io.github.harryl0l.a17.gallery.EditActivity {
    @Override protected boolean cropOnly() { return true; }
}
