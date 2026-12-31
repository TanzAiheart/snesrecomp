package io.snesrecomp.app;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.Rect;
import android.graphics.RectF;
import android.view.MotionEvent;
import android.view.View;

/**
 * The map in the top-left corner of the picture, and the full map a tap on it
 * opens. The title makes it from the game's own map data (runner/src/desktop/area_map.h):
 * one pixel per tile, in the game's colours.
 *
 * In the corner a small area is shown whole and a big one as a window that
 * follows the player. Over it: the player's arrow, a dot for each entrance, a
 * chest or a bag for what is still to be found. The game is paused while the
 * full map is open.
 */
public final class AreaMap {
    /** Source of map data; SnesGameActivity asks the title through JNI. */
    interface Source {
        int poll(int[] info, int[] pixels, int[] markers, int knownVersion);
    }

    // Slots of info[] (area_map.h).
    static final int VISIBLE = 0, W = 1, H = 2, PX = 3, PY = 4, FACING = 5, WORLD = 6,
            MARKERS = 7, VERSION = 8, INFO_COUNT = 9;
    static final int MAX = 256;

    final int[] info = new int[INFO_COUNT];
    final int[] pixels = new int[MAX * MAX];
    final int[] markers = new int[128 * 3];
    private int markerHash;
    Bitmap bitmap;
    int version = -1;

    /** Fetches the latest map; returns true when anything changed. */
    boolean update(Source src) {
        int oldX = info[PX], oldY = info[PY], oldF = info[FACING], oldVis = info[VISIBLE];
        int v = src.poll(info, pixels, markers, version);
        boolean changed = v != version;
        if (changed) {
            version = v;
            int w = info[W], h = info[H];
            if (w > 0 && h > 0) {
                if (bitmap == null || bitmap.getWidth() != w || bitmap.getHeight() != h) {
                    bitmap = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888);
                }
                bitmap.setPixels(pixels, 0, w, 0, 0, w, h);
            }
        }
        int hsh = info[MARKERS];
        for (int i = 0; i < info[MARKERS] * 3; i++) hsh = hsh * 31 + markers[i];
        boolean marks = hsh != markerHash;
        markerHash = hsh;
        return changed || marks || oldX != info[PX] || oldY != info[PY] || oldF != info[FACING]
                || oldVis != info[VISIBLE];
    }

    boolean visible() { return info[VISIBLE] != 0 && bitmap != null; }

    // ---- Drawing helpers shared by both views ----

    private static final Paint PIX = new Paint();       // nearest-neighbour scaling
    private static final Paint FILL = new Paint(Paint.ANTI_ALIAS_FLAG);
    private static final Paint LINE = new Paint(Paint.ANTI_ALIAS_FLAG);
    static {
        PIX.setFilterBitmap(false);
        LINE.setStyle(Paint.Style.STROKE);
    }

    /** Draws map tiles [sx, sy, sx+sw, sy+sh) into dst, then markers and party. */
    void draw(Canvas c, RectF dst, int sx, int sy, int sw, int sh, float alpha, float dp) {
        if (bitmap == null) return;
        PIX.setAlpha(Math.round(255 * alpha));
        int w = info[W], h = info[H];
        float k = dst.width() / sw;
        // The world map wraps, so draw it in up to four pieces.
        boolean wrap = info[WORLD] != 0;
        for (int oy = wrap ? -1 : 0; oy <= (wrap ? 1 : 0); oy++) {
            for (int ox = wrap ? -1 : 0; ox <= (wrap ? 1 : 0); ox++) {
                int bx = ox * w - sx, by = oy * h - sy;   // bitmap origin in window tiles
                Rect s = new Rect(Math.max(0, -bx), Math.max(0, -by),
                        Math.min(w, sw - bx), Math.min(h, sh - by));
                if (s.width() <= 0 || s.height() <= 0) continue;
                RectF d = new RectF(dst.left + (bx + s.left) * k, dst.top + (by + s.top) * k,
                        dst.left + (bx + s.right) * k, dst.top + (by + s.bottom) * k);
                c.drawBitmap(bitmap, s, d, PIX);
            }
        }
        // Entrances (world map), chests and hidden items.
        float mr = Math.max(2.5f * dp, k * 1.2f);
        float ir = Math.max(4f * dp, k * 1.5f);
        int a = Math.round(255 * alpha);
        for (int i = 0; i < info[MARKERS]; i++) {
            float x = wrapTo(markers[i * 3] + 0.5f - sx, sw, w, wrap);
            float y = wrapTo(markers[i * 3 + 1] + 0.5f - sy, sh, h, wrap);
            if (x < 0 || y < 0 || x > sw || y > sh) continue;
            float cx = dst.left + x * k, cy = dst.top + y * k;
            switch (markers[i * 3 + 2]) {
                case 1: drawChest(c, cx, cy, ir, a, dp); break;
                case 2: drawBag(c, cx, cy, ir, a, dp); break;
                default:
                    FILL.setColor(Color.argb(a, 255, 214, 64));
                    c.drawCircle(cx, cy, mr, FILL);
                    LINE.setColor(Color.argb(Math.round(220 * alpha), 40, 24, 0));
                    LINE.setStrokeWidth(Math.max(1f, dp * 0.8f));
                    c.drawCircle(cx, cy, mr, LINE);
            }
        }
        // Party arrow.
        float px = wrapTo(info[PX] + 0.5f - sx, sw, w, wrap), py = wrapTo(info[PY] + 0.5f - sy, sh, h, wrap);
        float cx = dst.left + px * k, cy = dst.top + py * k;
        float r = Math.max(5f * dp, k * 1.6f);
        Path p = new Path();
        p.moveTo(0, -r);
        p.lineTo(r * 0.8f, r * 0.75f);
        p.lineTo(0, r * 0.35f);
        p.lineTo(-r * 0.8f, r * 0.75f);
        p.close();
        c.save();
        c.translate(cx, cy);
        c.rotate(90f * (info[FACING] & 3));
        FILL.setColor(Color.rgb(235, 52, 52));
        c.drawPath(p, FILL);
        LINE.setColor(Color.WHITE);
        LINE.setStrokeWidth(Math.max(1.2f, dp * 1.2f));
        c.drawPath(p, LINE);
        c.restore();
    }

    /** A small treasure chest: brown box, darker lid band, gold latch. */
    private static void drawChest(Canvas c, float cx, float cy, float r, int a, float dp) {
        float w = r * 1.0f, h = r * 0.78f, round = r * 0.18f;
        RectF box = new RectF(cx - w, cy - h, cx + w, cy + h);
        FILL.setColor(Color.argb(a, 166, 98, 38));
        c.drawRoundRect(box, round, round, FILL);
        FILL.setColor(Color.argb(a, 110, 60, 20));
        c.drawRect(cx - w, cy - h * 0.18f, cx + w, cy + h * 0.12f, FILL);
        FILL.setColor(Color.argb(a, 255, 210, 70));
        c.drawRect(cx - r * 0.2f, cy - h * 0.3f, cx + r * 0.2f, cy + h * 0.32f, FILL);
        LINE.setColor(Color.argb(a, 40, 20, 5));
        LINE.setStrokeWidth(Math.max(1f, dp * 0.9f));
        c.drawRoundRect(box, round, round, LINE);
    }

    /** A small item bag: round tan sack with a tied neck. */
    private static void drawBag(Canvas c, float cx, float cy, float r, int a, float dp) {
        float by = cy + r * 0.22f, br = r * 0.78f;
        Path neck = new Path();
        neck.moveTo(cx - r * 0.32f, by - br * 0.75f);
        neck.lineTo(cx - r * 0.55f, cy - r);
        neck.lineTo(cx + r * 0.55f, cy - r);
        neck.lineTo(cx + r * 0.32f, by - br * 0.75f);
        neck.close();
        FILL.setColor(Color.argb(a, 214, 178, 112));
        LINE.setColor(Color.argb(a, 60, 38, 12));
        LINE.setStrokeWidth(Math.max(1f, dp * 0.9f));
        c.drawPath(neck, FILL);
        c.drawPath(neck, LINE);
        c.drawCircle(cx, by, br, FILL);
        c.drawCircle(cx, by, br, LINE);
        FILL.setColor(Color.argb(a, 150, 40, 40));
        c.drawRect(cx - r * 0.42f, by - br * 0.92f, cx + r * 0.42f, by - br * 0.68f, FILL);
    }

    private static float wrapTo(float v, int window, int size, boolean wrap) {
        if (!wrap) return v;
        if (v < 0) v += size;
        if (v > window && v - size >= 0) v -= size;
        return v;
    }

    // ---- Corner view ----

    static final class Corner extends View {
        private final AreaMap map;
        private final Runnable onTap;
        private final float dp;
        private final Paint frame = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final Paint back = new Paint();
        private float scale = 1f;
        private boolean enabled = true, suspended;

        Corner(Context c, AreaMap map, Runnable onTap) {
            super(c);
            this.map = map;
            this.onTap = onTap;
            dp = c.getResources().getDisplayMetrics().density;
            frame.setStyle(Paint.Style.STROKE);
            frame.setStrokeWidth(1.5f * dp);
            frame.setColor(Color.argb(200, 255, 255, 255));
            back.setColor(Color.argb(170, 0, 0, 0));
            setContentDescription("Mini map. Tap to open the full map.");
        }

        /** size: 0 small, 1 medium, 2 large. */
        void setStyle(boolean on, int size) {
            enabled = on;
            scale = new float[] { 0.75f, 1f, 1.3f }[Math.max(0, Math.min(2, size))];
            requestLayout();
            invalidate();
        }

        void setSuspended(boolean s) { suspended = s; invalidate(); }

        boolean shown() { return enabled && !suspended && map.visible(); }

        float pictureAspect = 4f / 3f;
        /** Where the touch controls at the top left end; 0 while they are hidden. */
        java.util.function.DoubleSupplier controlsEnd = () -> 0;

        /** Square box, top-left of the centred picture. */
        RectF box() {
            View parent = (View) getParent();
            int w = parent != null ? parent.getWidth() : getWidth();
            int h = parent != null ? parent.getHeight() : getHeight();
            float pw = Math.min(w, h * pictureAspect);
            float left = Math.max((w - pw) / 2f, (float) controlsEnd.getAsDouble()) + 8 * dp, top = 8 * dp;
            float side = Math.min(h * 0.30f, 150 * dp) * scale;
            return new RectF(left, top, left + side, top + side);
        }

        @Override
        protected void onDraw(Canvas c) {
            if (!shown()) return;
            RectF b = box();
            c.drawRoundRect(b, 6 * dp, 6 * dp, back);
            int w = map.info[W], h = map.info[H];
            // Window in tiles: whole area when it fits, else follow the party.
            int win = Math.max(w, h) <= 64 ? Math.max(w, h) : 48;
            int sx, sy;
            if (win >= Math.max(w, h)) {
                sx = (w - win) / 2; sy = (h - win) / 2;
            } else {
                sx = map.info[PX] - win / 2; sy = map.info[PY] - win / 2;
                if (map.info[WORLD] == 0) {
                    sx = Math.max(0, Math.min(w - win, sx));
                    sy = Math.max(0, Math.min(h - win, sy));
                }
            }
            c.save();
            c.clipRect(b);
            map.draw(c, b, sx, sy, win, win, 0.92f, dp);
            c.restore();
            c.drawRoundRect(b, 6 * dp, 6 * dp, frame);
        }

        @Override
        public boolean onTouchEvent(MotionEvent e) {
            if (!shown() || !box().contains(e.getX(), e.getY())) return false;
            if (e.getActionMasked() == MotionEvent.ACTION_UP) onTap.run();
            return true;
        }
    }

    // ---- Full screen map ----

    static final class Full extends View {
        private final AreaMap map;
        private final Runnable onClose;
        private final float dp;
        private final Paint text = new Paint(Paint.ANTI_ALIAS_FLAG);

        Full(Context c, AreaMap map, Runnable onClose) {
            super(c);
            this.map = map;
            this.onClose = onClose;
            dp = c.getResources().getDisplayMetrics().density;
            setBackgroundColor(Color.argb(240, 8, 10, 16));
            text.setColor(Color.rgb(200, 204, 216));
            text.setTextSize(14 * dp);
            text.setTextAlign(Paint.Align.CENTER);
            setClickable(true);
            setContentDescription("Map. Tap to close.");
        }

        @Override
        protected void onDraw(Canvas c) {
            int w = map.info[W], h = map.info[H];
            if (w <= 0 || h <= 0 || map.bitmap == null) return;
            float pad = 16 * dp, foot = 28 * dp;
            float k = Math.min((getWidth() - 2 * pad) / w, (getHeight() - 2 * pad - foot) / h);
            float dw = w * k, dh = h * k;
            float left = (getWidth() - dw) / 2f, top = (getHeight() - foot - dh) / 2f;
            map.draw(c, new RectF(left, top, left + dw, top + dh), 0, 0, w, h, 1f, dp);
            c.drawText("Tap anywhere or press B to close", getWidth() / 2f,
                    getHeight() - 12 * dp, text);
        }

        @Override
        public boolean onTouchEvent(MotionEvent e) {
            if (e.getActionMasked() == MotionEvent.ACTION_UP) onClose.run();
            return true;
        }
    }
}
