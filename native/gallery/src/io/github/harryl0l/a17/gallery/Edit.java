package io.github.harryl0l.a17.gallery;

import android.graphics.ColorMatrix;
import android.graphics.Matrix;
import android.graphics.RectF;

/** What is done to a photo: turned and mirrored, then cropped, then its colours. */
final class Edit {
    static final String[] ADJUST = {"Brightness", "Contrast", "Saturation", "Warmth"};
    static final String[] FILTERS = {"None", "Vivid", "Golden", "Cool", "Fade", "Mono", "Noir", "Sepia"};

    final int width, height;       // the photo's
    final Matrix turn = new Matrix();  // about its middle
    boolean sideways;
    final RectF crop = new RectF(0, 0, 1, 1);  // of the turned photo
    final int[] adjust = new int[ADJUST.length];  // -100 to 100
    int filter;

    Edit(int width, int height) {
        this.width = width;
        this.height = height;
    }

    int turnedWidth() { return sideways ? height : width; }
    int turnedHeight() { return sideways ? width : height; }

    void rotate() {
        turn.postRotate(90);
        sideways = !sideways;
        crop.set(1 - crop.bottom, crop.left, 1 - crop.top, crop.right);
    }

    void flip() {
        turn.postScale(-1, 1);
        crop.set(1 - crop.right, crop.top, 1 - crop.left, crop.bottom);
    }

    /** The largest crop of this shape (width by height), in the middle. */
    void shape(float ratio) {
        float w = ratio * turnedHeight() / turnedWidth(), h = 1;
        if (w > 1) {
            h = 1 / w;
            w = 1;
        }
        crop.set((1 - w) / 2, (1 - h) / 2, (1 + w) / 2, (1 + h) / 2);
    }

    boolean changed() {
        for (int a : adjust) if (a != 0) return true;
        return filter != 0 || !turn.isIdentity() || !crop.equals(new RectF(0, 0, 1, 1));
    }

    /** From a bitmap of the photo, whatever its size, to the turned photo in this place. */
    Matrix matrix(int bitmapWidth, int bitmapHeight, RectF to) {
        Matrix m = new Matrix();
        m.setTranslate(-bitmapWidth / 2f, -bitmapHeight / 2f);
        m.postScale(1f / bitmapWidth, 1f / bitmapHeight);
        m.postConcat(turn);
        m.postScale(to.width(), to.height());
        m.postTranslate(to.centerX(), to.centerY());
        return m;
    }

    ColorMatrix colors() {
        ColorMatrix m = filter(filter);
        m.postConcat(scale((float) Math.pow(2, adjust[0] / 100f)));
        m.postConcat(contrast(1 + adjust[1] * .006f));
        m.postConcat(saturation(1 + adjust[2] / 100f));
        m.postConcat(warm(adjust[3] * .0025f));
        return m;
    }

    static ColorMatrix filter(int i) {
        ColorMatrix m = new ColorMatrix();
        switch (FILTERS[i]) {
            case "Vivid": m = saturation(1.35f); m.postConcat(contrast(1.12f)); break;
            case "Golden": m = saturation(1.1f); m.postConcat(warm(.16f)); break;
            case "Cool": m = warm(-.14f); m.postConcat(contrast(1.05f)); break;
            case "Fade": m = saturation(.75f); m.postConcat(new ColorMatrix(new float[] {
                    .8f, 0, 0, 0, 38, 0, .8f, 0, 0, 36, 0, 0, .8f, 0, 40, 0, 0, 0, 1, 0})); break;
            case "Mono": m = saturation(0); break;
            case "Noir": m = saturation(0); m.postConcat(contrast(1.5f)); break;
            case "Sepia": m = saturation(0); m.postConcat(new ColorMatrix(new float[] {
                    1.05f, 0, 0, 0, 14, 0, .93f, 0, 0, 4, 0, 0, .74f, 0, 0, 0, 0, 0, 1, 0})); break;
            default:
        }
        return m;
    }

    private static ColorMatrix scale(float s) {
        ColorMatrix m = new ColorMatrix();
        m.setScale(s, s, s, 1);
        return m;
    }

    private static ColorMatrix saturation(float s) {
        ColorMatrix m = new ColorMatrix();
        m.setSaturation(s);
        return m;
    }

    private static ColorMatrix contrast(float s) {
        float t = 128 * (1 - s);
        return new ColorMatrix(new float[] {s, 0, 0, 0, t, 0, s, 0, 0, t, 0, 0, s, 0, t, 0, 0, 0, 1, 0});
    }

    private static ColorMatrix warm(float w) {
        ColorMatrix m = new ColorMatrix();
        m.setScale(1 + w, 1, 1 - w, 1);
        return m;
    }
}
