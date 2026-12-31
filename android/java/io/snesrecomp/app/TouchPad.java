package io.snesrecomp.app;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.view.HapticFeedbackConstants;
import android.view.MotionEvent;
import android.view.View;

/**
 * On-screen SNES pad.
 *
 * Layout: the game picture is 4:3 and centred, so on a wide phone the
 * controls live in the black bars either side of it and never cover the
 * game: joystick on the left, face buttons on the right, L and R at the top
 * of each bar. Select and Start are small and sit side by side at the bottom
 * centre, over the edge of the picture. On a screen too square for bars the
 * same layout shrinks into the bottom corners.
 *
 * The joystick is digital (8 directions), like the SNES pad. Where the game
 * itself only goes four ways (SnesGameActivity.fourWay), a circle cut in four
 * takes its place, by itself. The finger that lands on either owns it until lifted, however
 * far it slides, also while one turns into the other.
 *
 * Every touch event rebuilds the full button mask from the pointers still
 * down, so sliding a finger between buttons works and nothing sticks. Bit
 * order is the framework's android_host order:
 * B Y Select Start Up Down Left Right A X L R (bit 0 to 11).
 *
 * A title with something of its own to touch (a small map to drag) extends this
 * and gives it a finger: ownTouch, ownPointer, ownEnd. docs/ANDROID_APP.md.
 */
public class TouchPad extends View {
    public interface Sink { void buttons(int mask); }
    public interface Menu { void open(); }
    public interface FourWay { boolean now(); }

    public static final int B = 1, Y = 1 << 1, SELECT = 1 << 2, START = 1 << 3, UP = 1 << 4,
            DOWN = 1 << 5, LEFT = 1 << 6, RIGHT = 1 << 7, A = 1 << 8, X = 1 << 9,
            L = 1 << 10, R = 1 << 11;
    private static final int[] FACE = { X, A, B, Y };
    private static final int[] QUARTERS = { RIGHT, UP, LEFT, DOWN }; // counter-clockwise

    private final Sink sink;
    private Menu onMenu, onMap;
    private boolean mapLit;
    // The report button: a tap reports; held still, it can be dragged elsewhere.
    public interface Moved { void to(float x, float y); }
    private Menu onReport;
    private Moved onReportMoved;
    private float reportAtX = -1, reportAtY = -1; // where the player put it, of the width and height
    private int reportId = -1;                    // pointer on it, or -1
    private boolean reportDrag;
    private float reportDownX, reportDownY;
    private final Runnable reportHold = () -> {
        if (reportId < 0) return;
        reportDrag = true;
        performHapticFeedback(HapticFeedbackConstants.LONG_PRESS);
        invalidate();
    };
    private final Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint ring = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint text = new Paint(Paint.ANTI_ALIAS_FLAG);
    private static final int DIRS = UP | DOWN | LEFT | RIGHT;
    private int mask;
    private int stickId = -1;       // pointer holding the joystick, or -1
    private float stickDx, stickDy; // that finger, from the stick's centre
    private float knobX, knobY;     // knob offset from the stick's centre
    private FourWay fourWaySource;
    private boolean fourWay;
    private FourWay mapSource;
    private boolean mapFree = true;
    private static final int POLL_MS = 100;
    private final Runnable poll = this::pollFourWay;
    protected final float density;
    private boolean gamepad;
    private Boolean userChoice;
    private float sizeScale = 1f, opacity = 0.6f;
    private int tick = 1;           // 0 = no vibration, to 3

    // Layout, recomputed on size change.
    private float stickX, stickY, stickR, faceX, faceY, faceR, btnR, gearX, gearY, gearR;
    private final Path shape = new Path();
    private final RectF arc = new RectF();
    private final RectF lRect = new RectF(), rRect = new RectF(), selRect = new RectF(), startRect = new RectF();

    public TouchPad(Context c, Sink sink) {
        super(c);
        this.sink = sink;
        density = c.getResources().getDisplayMetrics().density;
        ring.setStyle(Paint.Style.STROKE);
        text.setTextAlign(Paint.Align.CENTER);
        text.setFakeBoldText(true);
    }

    public void setOnMenu(Menu m) { onMenu = m; }

    /** What the map button does; null: there is none. */
    public void setOnMap(Menu m) { if (m != onMap) { onMap = m; invalidate(); } }
    /** Asked ten times a second and when it is tapped: may the map button be there now? */
    public void setMapSource(FourWay s) { mapSource = s; }
    private boolean mapThere() { return onMap != null && mapFree; }
    /** The small map is on: the button shows it. */
    public void setMapLit(boolean lit) { if (lit != mapLit) { mapLit = lit; invalidate(); } }
    public float mapX() { return getWidth() - gearX; }
    public float mapY() { return gearY; }
    public float mapR() { return gearR; }

    /** What the report button does; null: there is none. at: 0..1, or below 0 for its own place. */
    public void setOnReport(Menu m, Moved moved, float atX, float atY) {
        onReport = m;
        onReportMoved = moved;
        reportAtX = atX;
        reportAtY = atY;
        invalidate();
    }
    private float reportX() {
        float x = reportAtX < 0 ? mapX() - 3.2f * gearR : reportAtX * getWidth();
        return Math.max(gearR, Math.min(getWidth() - gearR, x));
    }
    private float reportY() {
        float y = reportAtY < 0 ? gearY : reportAtY * getHeight();
        return Math.max(gearR, Math.min(getHeight() - gearR, y));
    }

    /** The finger on the report button. It is nobody else's until lifted. */
    private boolean reportTouch(MotionEvent e, int action) {
        if (onReport == null) return false;
        int i = e.getActionIndex();
        if (action == MotionEvent.ACTION_DOWN || action == MotionEvent.ACTION_POINTER_DOWN) {
            if (action == MotionEvent.ACTION_DOWN) reportId = -1;
            if (reportId < 0 && Math.hypot(e.getX(i) - reportX(), e.getY(i) - reportY()) < gearR * 1.4f) {
                reportId = e.getPointerId(i);
                reportDrag = false;
                reportDownX = e.getX(i);
                reportDownY = e.getY(i);
                postDelayed(reportHold, 600);
                invalidate();
                return true;
            }
            return false;
        }
        if (reportId < 0) return false;
        if (action == MotionEvent.ACTION_CANCEL) { reportEnd(); return false; }
        int at = e.findPointerIndex(reportId);
        if (at < 0) { reportEnd(); return false; }
        if (action == MotionEvent.ACTION_MOVE) {
            if (reportDrag) {
                reportAtX = e.getX(at) / getWidth();
                reportAtY = e.getY(at) / getHeight();
                invalidate();
            } else if (Math.hypot(e.getX(at) - reportDownX, e.getY(at) - reportDownY) > gearR * 2) reportEnd(); // slid off: no report
            return false;
        }
        if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_POINTER_UP && i == at) {
            boolean dragged = reportDrag;
            reportEnd();
            if (dragged) onReportMoved.to(reportAtX, reportAtY);
            else {
                click();
                onReport.open();
            }
        }
        return false;
    }

    private void reportEnd() {
        removeCallbacks(reportHold);
        reportId = -1;
        reportDrag = false;
        invalidate();
    }

    // ---- Something of the title's own under the buttons ----

    /** Before the buttons get the event. True: it was only for the title's own thing. */
    protected boolean ownTouch(MotionEvent e, int action) { return false; }
    /** The finger on it, which then presses no button, or -1. */
    protected int ownPointer() { return -1; }
    /** Let go of it: the menu opened, or the app lost the screen. */
    protected void ownEnd() { }

    /** A button is there, so the title's own thing must leave the finger to it. */
    protected final boolean onButton(float x, float y) {
        if (Math.hypot(x - gearX, y - gearY) < gearR * 1.5f || mapThere() && Math.hypot(x - mapX(), y - mapY()) < gearR * 1.5f
                || onReport != null && Math.hypot(x - reportX(), y - reportY()) < gearR * 1.4f) return true;
        return padVisible() && (hit(x, y) != 0 || Math.hypot(x - stickX, y - stickY) < stickR * 1.4f);
    }

    /** Asked ten times a second: does the game go four ways right now? */
    public void setFourWaySource(FourWay s) { fourWaySource = s; }

    @Override
    protected void onAttachedToWindow() {
        super.onAttachedToWindow();
        post(poll);
    }

    @Override
    protected void onDetachedFromWindow() {
        removeCallbacks(poll);
        super.onDetachedFromWindow();
    }

    private void pollMap() {
        boolean now = mapSource == null || mapSource.now();
        if (now == mapFree) return;
        mapFree = now;
        invalidate();
    }

    private void pollFourWay() {
        removeCallbacks(poll);
        postDelayed(poll, POLL_MS);
        pollMap();
        if (fourWaySource == null) return;
        boolean now = fourWaySource.now();
        if (now == fourWay) return;
        fourWay = now;
        // A thumb already on it carries on under the new rule.
        if (stickId >= 0) update(mask & ~DIRS | direction(0));
        invalidate();
    }

    /** size 0.6..1.4, opacity 0.15..1. */
    public void setStyle(float size, float alpha, boolean haptic) { setStyle(size, alpha, haptic ? 1 : 0); }

    /** haptic: 0 (off) to 3. */
    public void setStyle(float size, float alpha, int haptic) {
        sizeScale = Math.max(0.6f, Math.min(1.4f, size));
        opacity = Math.max(0.15f, Math.min(1f, alpha));
        tick = haptic;
        if (getWidth() > 0) onSizeChanged(getWidth(), getHeight(), 0, 0);
        invalidate();
    }

    /** null = automatic (hidden while a controller is connected). */
    public void setUserChoice(Boolean visible) {
        userChoice = visible;
        if (!padVisible()) release();
        invalidate();
    }

    /** Lets go of everything: the menu opened, or the app lost the screen. */
    public void letGo() { reportEnd(); ownEnd(); release(); invalidate(); }

    public void setGamepadPresent(boolean present) {
        gamepad = present;
        if (!padVisible()) release();
        invalidate();
    }

    /** The right end of L, for what else is at the top left; 0 while hidden. */
    final double shoulderEnd() { return padVisible() ? lRect.right : 0; }

    private boolean padVisible() { return userChoice != null ? userChoice : !gamepad; }

    @Override
    protected void onSizeChanged(int w, int h, int ow, int oh) {
        float d = getResources().getDisplayMetrics().density;
        // Width of the bar beside a centred 4:3 picture.
        float bar = (w - h * 4f / 3f) / 2f;
        boolean bars = bar >= 120 * d;
        float side = bars ? bar : Math.min(w * 0.3f, 200 * d);

        // Cluster radius: fill most of the bar, stay a sensible thumb size.
        float r = Math.min(side * 0.42f, h * 0.21f);
        r = Math.min(r, 95 * d) * sizeScale;
        r = Math.min(r, side * 0.48f);
        stickR = r;
        faceR = r;
        btnR = faceR * 0.34f;

        float cy = bars ? h * 0.60f : h - side * 0.5f;
        stickX = side / 2f;
        faceX = w - side / 2f;
        stickY = faceY = Math.min(cy, h - r - 46 * d);

        // Shoulders: wide pills at the top of each bar.
        float sw = Math.min(side * 0.80f, r * 2.2f), sh = Math.max(34 * d, r * 0.42f);
        float top = 14 * d;
        lRect.set(side / 2f - sw / 2, top, side / 2f + sw / 2, top + sh);
        rRect.set(w - side / 2f - sw / 2, top, w - side / 2f + sw / 2, top + sh);

        // Select / Start: small pills side by side at the bottom centre.
        float pw = 46 * d * sizeScale, ph = 18 * d * sizeScale, gap = 18 * d;
        float py = h - ph - 6 * d;
        selRect.set(w / 2f - gap / 2 - pw, py, w / 2f - gap / 2, py + ph);
        startRect.set(w / 2f + gap / 2, py, w / 2f + gap / 2 + pw, py + ph);

        // Menu button: tucked between L and the joystick.
        gearR = 16 * d;
        gearX = side / 2f;
        gearY = (lRect.bottom + (stickY - stickR)) / 2f;
        if (gearY - gearR < lRect.bottom + 4 * d) gearY = lRect.bottom + gearR + 6 * d;

        ring.setStrokeWidth(Math.max(2f, 1.5f * d));
    }

    // Face buttons in the SNES diamond: X top, A right, B bottom, Y left.
    private float[] facePos(int bit) {
        float o = faceR - btnR;
        switch (bit) {
            case X: return new float[] { faceX, faceY - o };
            case A: return new float[] { faceX + o, faceY };
            case B: return new float[] { faceX, faceY + o };
            default: return new float[] { faceX - o, faceY };
        }
    }

    /** Moves the knob to the finger and returns the direction it is held in. */
    private int stick(float x, float y) {
        stickDx = x - stickX;
        stickDy = y - stickY;
        return direction(mask & DIRS);
    }

    /** The direction of the finger on the stick; held = the one before. */
    private int direction(int held) {
        float dx = stickDx, dy = stickDy;
        float dist = (float) Math.hypot(dx, dy), reach = stickR * 0.6f;
        float k = dist > reach ? reach / dist : 1f;
        knobX = dx * k;
        knobY = dy * k;
        if (dist < stickR * 0.22f) return 0;
        double ang = Math.toDegrees(Math.atan2(-dy, dx));
        if (ang < 0) ang += 360;
        if (fourWay) return quarter(ang, held);
        // Diagonals get a narrower 30-degree slice so straight lines are easy.
        if (ang < 30 || ang >= 330) return RIGHT;
        if (ang < 60) return RIGHT | UP;
        if (ang < 120) return UP;
        if (ang < 150) return UP | LEFT;
        if (ang < 210) return LEFT;
        if (ang < 240) return LEFT | DOWN;
        if (ang < 300) return DOWN;
        return DOWN | RIGHT;
    }

    /** Quarters meet on the diagonals. The held one reaches 6 degrees past them,
     *  so a thumb resting on a border does not flicker between two. */
    private static int quarter(double ang, int held) {
        for (int i = 0; i < 4; i++) {
            double off = Math.abs(ang - i * 90);
            if (QUARTERS[i] == held && Math.min(off, 360 - off) <= 51) return held;
        }
        return QUARTERS[(int) ((ang + 45) / 90) % 4];
    }

    private int hit(float x, float y) {
        int m = 0;
        if (Math.hypot(x - faceX, y - faceY) < faceR * 1.45f) {
            int best = 0;
            double bestD = Double.MAX_VALUE;
            for (int bit : FACE) {
                float[] p = facePos(bit);
                double dd = Math.hypot(x - p[0], y - p[1]);
                if (dd < bestD) { bestD = dd; best = bit; }
            }
            m |= best;
            // A thumb resting between two buttons presses both.
            for (int bit : FACE) {
                if (bit == best) continue;
                float[] p = facePos(bit);
                if (Math.hypot(x - p[0], y - p[1]) < btnR * 1.1f) m |= bit;
            }
        }
        if (inside(lRect, x, y)) m |= L;
        if (inside(rRect, x, y)) m |= R;
        if (inside(selRect, x, y)) m |= SELECT;
        if (inside(startRect, x, y)) m |= START;
        return m;
    }

    private boolean inside(RectF r, float x, float y) {
        float g = Math.max(r.height() * 0.4f, 8 * density); // small pills stay easy to hit
        return x >= r.left - g && x <= r.right + g && y >= r.top - g && y <= r.bottom + g;
    }

    @Override
    public boolean onTouchEvent(MotionEvent e) {
        int action = e.getActionMasked();
        int reporting = reportId;
        boolean onlyReport = reportTouch(e, action);
        if (reportId >= 0) reporting = reportId;
        if (onlyReport) return true; // the others are still where they were
        int own = ownPointer();
        if (ownTouch(e, action)) return true;
        if (ownPointer() >= 0) own = ownPointer();
        if (action == MotionEvent.ACTION_DOWN || action == MotionEvent.ACTION_POINTER_DOWN) {
            int i = e.getActionIndex();
            if (Math.hypot(e.getX(i) - gearX, e.getY(i) - gearY) < gearR * 1.5f) {
                release();
                if (onMenu != null) onMenu.open();
                return true;
            }
            if (onMap != null) pollMap();
            if (mapThere() && Math.hypot(e.getX(i) - mapX(), e.getY(i) - mapY()) < gearR * 1.5f) {
                release();
                onMap.open();
                return true;
            }
        }
        if (!padVisible()) return reporting >= 0 || own >= 0;
        if (action == MotionEvent.ACTION_DOWN) stickId = -1;
        if (action == MotionEvent.ACTION_DOWN || action == MotionEvent.ACTION_POINTER_DOWN) {
            int i = e.getActionIndex();
            if (stickId < 0 && Math.hypot(e.getX(i) - stickX, e.getY(i) - stickY) < stickR * 1.4f)
                stickId = e.getPointerId(i);
        }
        int m = 0;
        boolean held = false;
        if (action != MotionEvent.ACTION_UP && action != MotionEvent.ACTION_CANCEL) {
            int skip = action == MotionEvent.ACTION_POINTER_UP ? e.getActionIndex() : -1;
            for (int i = 0; i < e.getPointerCount(); i++) {
                if (i == skip || e.getPointerId(i) == reporting || e.getPointerId(i) == own) continue;
                if (e.getPointerId(i) == stickId) {
                    held = true;
                    m |= stick(e.getX(i), e.getY(i));
                } else {
                    m |= hit(e.getX(i), e.getY(i));
                }
            }
        }
        if (!held) centreStick();
        update(m);
        invalidate(); // the knob moves even when the direction does not change
        return true;
    }

    /** A tick for a button; without the permission, the system's own. */
    private void click() {
        if (tick > 0 && !Haptics.touch(tick)) performHapticFeedback(HapticFeedbackConstants.KEYBOARD_TAP);
    }

    private void centreStick() { stickId = -1; knobX = knobY = 0; }

    private void release() { centreStick(); update(0); }

    private void update(int m) {
        if (m == mask) return;
        // Buttons click; the joystick does not, or rolling it would buzz.
        if ((m & ~mask & (fourWay ? ~0 : ~DIRS)) != 0) click();
        mask = m;
        sink.buttons(m);
        invalidate();
    }

    private int a(int base) { return Math.round(base * opacity); }

    @Override
    protected void onDraw(Canvas c) {
        drawGear(c); // always there: it is the way back from hidden controls
        if (mapThere()) drawMapIcon(c, mapX(), mapY(), gearR, a(255), mapLit, density);
        if (onReport != null) drawReport(c);
        if (!padVisible()) return;

        if (fourWay) drawQuarters(c);
        else drawStick(c);

        // Face buttons, SNES colours.
        drawFace(c, X, "X", Color.rgb(96, 110, 210));
        drawFace(c, A, "A", Color.rgb(206, 58, 64));
        drawFace(c, B, "B", Color.rgb(232, 186, 44));
        drawFace(c, Y, "Y", Color.rgb(52, 158, 86));

        drawPill(c, lRect, "L", L);
        drawPill(c, rRect, "R", R);
        drawPill(c, selRect, "SELECT", SELECT);
        drawPill(c, startRect, "START", START);
    }

    /** Four quarters of a ring with an arrow each; the held one lights up. */
    private void drawQuarters(Canvas c) {
        float out = stickR * 0.95f, in = stickR * 0.26f, gap = 3 * density;
        for (int i = 0; i < 4; i++) {
            boolean on = (mask & QUARTERS[i]) != 0;
            c.save();
            c.translate(stickX, stickY);
            c.rotate(-90 * i); // drawn as the right one
            // Pull the straight sides in by half the gap, the same all along.
            float ao = (float) Math.toDegrees(Math.asin(gap / 2 / out));
            float ai = (float) Math.toDegrees(Math.asin(gap / 2 / in));
            shape.rewind();
            arc.set(-out, -out, out, out);
            shape.arcTo(arc, -45 + ao, 90 - 2 * ao);
            arc.set(-in, -in, in, in);
            shape.arcTo(arc, 45 - ai, -90 + 2 * ai);
            shape.close();
            fill.setColor(on ? Color.argb(a(235), 200, 204, 220) : Color.argb(a(150), 40, 42, 52));
            c.drawPath(shape, fill);
            ring.setColor(Color.argb(a(160), 200, 204, 220));
            c.drawPath(shape, ring);
            float x = stickR * 0.65f, s = stickR * 0.13f;
            shape.rewind();
            shape.moveTo(x + s, 0);
            shape.lineTo(x - s * 0.75f, -s);
            shape.lineTo(x - s * 0.75f, s);
            shape.close();
            fill.setColor(on ? Color.argb(a(255), 30, 30, 40) : Color.argb(a(235), 235, 238, 245));
            c.drawPath(shape, fill);
            c.restore();
        }
    }

    /** A ring with a knob that follows the thumb. */
    private void drawStick(Canvas c) {
        boolean moving = (mask & DIRS) != 0;
        fill.setColor(Color.argb(a(120), 40, 42, 52));
        c.drawCircle(stickX, stickY, stickR * 0.95f, fill);
        ring.setColor(Color.argb(a(160), 200, 204, 220));
        c.drawCircle(stickX, stickY, stickR * 0.95f, ring);
        fill.setColor(Color.argb(a(moving ? 235 : 170), 200, 204, 220));
        c.drawCircle(stickX + knobX, stickY + knobY, stickR * 0.42f, fill);
    }

    private void drawGear(Canvas c) {
        fill.setColor(Color.argb(a(200), 12, 16, 28));
        c.drawCircle(gearX, gearY, gearR, fill);
        ring.setColor(Color.argb(a(200), 200, 204, 220));
        c.drawCircle(gearX, gearY, gearR, ring);
        float g = gearR * 0.62f, width = ring.getStrokeWidth();
        ring.setColor(Color.argb(a(255), 255, 255, 255));
        ring.setStrokeWidth(gearR * 0.24f);
        for (int i = 0; i < 8; i++) {
            double t = i * Math.PI / 4;
            float cos = (float) Math.cos(t), sin = (float) Math.sin(t);
            c.drawLine(gearX + cos * g * 0.7f, gearY + sin * g * 0.7f, gearX + cos * g, gearY + sin * g, ring);
        }
        c.drawCircle(gearX, gearY, g * 0.55f, ring);
        ring.setStrokeWidth(width);
    }

    /** A speech bubble with an exclamation mark. */
    private void drawReport(Canvas c) {
        boolean on = reportId >= 0;
        float x = reportX(), y = reportY(), r = reportDrag ? gearR * 1.3f : gearR, w = r * 0.58f, h = r * 0.44f, up = y - r * 0.1f;
        fill.setColor(on ? Color.argb(a(255), 250, 214, 90) : Color.argb(a(200), 12, 16, 28));
        c.drawCircle(x, y, r, fill);
        ring.setColor(Color.argb(a(200), 200, 204, 220));
        c.drawCircle(x, y, r, ring);
        int ink = on ? Color.argb(a(255), 40, 34, 10) : Color.argb(a(255), 255, 255, 255);
        ring.setColor(ink);
        shape.rewind();
        arc.set(x - w, up - h, x + w, up + h);
        shape.addRoundRect(arc, h * 0.5f, h * 0.5f, Path.Direction.CW);
        c.drawPath(shape, ring);
        fill.setColor(ink);
        shape.rewind();
        shape.moveTo(x - w * 0.45f, up + h);
        shape.lineTo(x + w * 0.15f, up + h);
        shape.lineTo(x - w * 0.4f, up + h * 1.75f);
        shape.close();
        c.drawPath(shape, fill);
        c.drawRect(x - r * 0.06f, up - h * 0.6f, x + r * 0.06f, up + h * 0.15f, fill);
        c.drawCircle(x, up + h * 0.5f, r * 0.075f, fill);
    }

    private void drawFace(Canvas c, int bit, String label, int color) {
        float[] p = facePos(bit);
        boolean on = (mask & bit) != 0;
        fill.setColor(Color.argb(a(on ? 255 : 170), Color.red(color), Color.green(color), Color.blue(color)));
        c.drawCircle(p[0], p[1], on ? btnR * 0.92f : btnR, fill);
        ring.setColor(Color.argb(a(on ? 255 : 140), 255, 255, 255));
        c.drawCircle(p[0], p[1], on ? btnR * 0.92f : btnR, ring);
        text.setColor(Color.argb(a(on ? 255 : 230), 255, 255, 255));
        text.setTextSize(btnR * 0.85f);
        c.drawText(label, p[0], p[1] - (text.descent() + text.ascent()) / 2, text);
    }

    private void drawPill(Canvas c, RectF r, String label, int bit) {
        boolean on = (mask & bit) != 0;
        float rad = r.height() / 2;
        fill.setColor(on ? Color.argb(a(230), 255, 255, 255) : Color.argb(a(150), 40, 42, 52));
        c.drawRoundRect(r, rad, rad, fill);
        ring.setColor(Color.argb(a(160), 200, 204, 220));
        c.drawRoundRect(r, rad, rad, ring);
        text.setColor(on ? Color.argb(a(255), 30, 30, 40) : Color.argb(a(235), 235, 238, 245));
        text.setTextSize(r.height() * (label.length() > 1 ? 0.42f : 0.58f));
        c.drawText(label, r.centerX(), r.centerY() - (text.descent() + text.ascent()) / 2, text);
    }

    /** The map button: a folded map. A map page of the title can draw the same one. */
    public static void drawMapIcon(Canvas c, float x, float y, float r, int alpha, boolean lit, float d) {
        Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
        p.setColor(lit ? Color.rgb(250, 214, 90) : Color.rgb(30, 32, 48));
        p.setAlpha(lit ? alpha : alpha * 3 / 5);
        c.drawCircle(x, y, r, p);
        p.setStyle(Paint.Style.STROKE);
        p.setStrokeJoin(Paint.Join.ROUND);
        p.setStrokeWidth(Math.max(2f, 1.5f * d));
        p.setColor(lit ? Color.rgb(40, 34, 10) : Color.WHITE);
        p.setAlpha(alpha);
        c.drawCircle(x, y, r, p);
        float w = r * 0.58f, h = r * 0.42f, f = r * 0.16f, third = w * 2 / 3;
        Path m = new Path();
        m.moveTo(x - w, y - h + f);
        m.lineTo(x - w + third, y - h - f);
        m.lineTo(x - w + 2 * third, y - h + f);
        m.lineTo(x + w, y - h - f);
        m.lineTo(x + w, y + h - f);
        m.lineTo(x - w + 2 * third, y + h + f);
        m.lineTo(x - w + third, y + h - f);
        m.lineTo(x - w, y + h + f);
        m.close();
        m.moveTo(x - w + third, y - h - f);
        m.lineTo(x - w + third, y + h - f);
        m.moveTo(x - w + 2 * third, y - h + f);
        m.lineTo(x - w + 2 * third, y + h + f);
        c.drawPath(m, p);
    }
}
