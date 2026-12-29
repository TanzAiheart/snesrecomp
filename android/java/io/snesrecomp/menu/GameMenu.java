package io.snesrecomp.menu;

import android.content.Context;
import android.content.SharedPreferences;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.view.MotionEvent;
import android.view.View;
import android.widget.Toast;

import java.io.File;
import java.text.DateFormat;
import java.text.SimpleDateFormat;
import java.util.ArrayList;
import java.util.Calendar;
import java.util.Date;
import java.util.GregorianCalendar;
import java.util.List;
import java.util.Locale;
import java.util.TimeZone;

/**
 * The in-game menu shared by our ports (snesrecomp docs/APP_MENU.md): a drawer with tabs on the left and rows on the right,
 * after the author's Metal Max Returns app. The game is paused while it is
 * open, and keeps being drawn, so a shader or a screen shape shows at once.
 *
 * A row with "&lt; value &gt;" steps forward when tapped, and back when the left
 * half of the value is tapped. Rows that lose something ask for a second tap.
 *
 * Choices live in the "menu" preferences (touch controls in "overlay", which
 * the launcher also edits) and are sent to the engine when the game starts.
 */
public class GameMenu extends View {
    interface Done { void done(boolean ok); }

    /** What the title's game activity provides. */
    public interface Host {
        String title();
        String version();
        /** The menu changed the "overlay" preferences: apply them to the pad. */
        void controlsChanged();
        /** Hide the menu and unpause. */
        void resumeGame();
        void quitGame();
        /** The port draws a wider picture itself: offer it as a screen shape. */
        default boolean hasWidescreen() { return false; }
        /** The cartridge has a clock the game waits on: offer to move it forward. */
        default boolean hasClock() { return false; }
        /** Days worth going to, by the calendar of the game. */
        default List<Day> clockDays() { return new ArrayList<>(); }
        /** Shown before a skip of an hour or more; null = nothing to say. */
        default String clockWarning() { return null; }
    }

    /** A yearly date, and how many days it lasts. */
    public static final class Day {
        final String name;
        final int month, day, length;
        public Day(String name, int month, int day, int length) {
            this.name = name; this.month = month; this.day = day; this.length = length;
        }
    }

    /** The menu's way to the engine and the player; tests replace it. */
    static class Engine {
        private final Context context;
        private final Handler ui = new Handler(Looper.getMainLooper());
        Engine(Context c) { context = c; }

        /** The cartridge clock, in seconds since 1970 of its own time; -1 = none. */
        long clock() { return nativeClock(); }

        int post(int command, int value, String text) { return nativePost(command, value, text); }

        /** Runs then.done(true or false) once the emulation thread has answered. */
        void await(int sequence, Done then) { poll(sequence, then, 0); }

        /** Two minutes: the first requests wait for the game to start. */
        private static final int TRIES = 4800;

        private void poll(int sequence, Done then, int tries) {
            int result = nativeResult(sequence);
            if (result < 0 && tries < TRIES) ui.postDelayed(() -> poll(sequence, then, tries + 1), 25);
            else then.done(result == 1);
        }

        File stateFile(int slot) {
            String path = nativeStatePath(slot);
            return path.startsWith("/") ? new File(path) : new File(context.getFilesDir(), path);
        }

        /** The title packed this preset and put it in its data folder. */
        boolean hasShader(String name) { return new File(context.getFilesDir(), shaderPath(name)).isFile(); }

        void say(String text) { Toast.makeText(context, text, Toast.LENGTH_SHORT).show(); }
    }

    // runner/src/desktop/android_menu.c
    private static native int nativePost(int command, int value, String text);
    private static native int nativeResult(int sequence);
    private static native long nativeClock();
    private static native String nativeStatePath(int slot);

    // SnesAndroidCommand (runner/src/desktop/android_host.h). The numbers left out belong to the
    // full menu on the Rage4CalmSnesRecomp branch: speed, packs, sound timing and music.
    static final int SAVE_STATE = 0, LOAD_STATE = 1, RESET = 2, VOLUME = 4, SHOW_FPS = 5,
            SCREEN = 6, SHADER = 7, CLOCK_SKIP = 40;
    /** SNES_SAVESTATE_SLOTS: slots 0 to 11, and the quick slot after them. */
    private static final int SLOTS = 12, QUICK_SLOT = 12;

    private static final String[] TABS = { "Display", "Controls", "Audio", "Saves", "System", "Time" };
    private static final int SYSTEM = 4, TIME = 5;
    private static final String[] SKIP_NAMES = { "10 minutes", "50 minutes", "1 hour", "6 hours", "1 day", "1 week", "30 days" };
    private static final int[] SKIPS = { 600, 3000, 3600, 21600, 86400, 604800, 2592000 };
    private static final String[] HOUR_NAMES = { "Morning (9 AM)", "Noon", "Evening (6 PM)", "Night (9 PM)" };
    private static final int[] HOURS = { 9, 12, 18, 21 };
    private static final String[] SHADERS = { "Off", "Sharp Shimmerless", "CRT Easymode", "CRT GDV Trinitron" };
    /** runner/assets/shaders; stored by name, so the list can change. */
    private static final String[] SHADER_FILES = { "", "sharp-shimmerless", "crt-easymode", "crt-gdv-mini-ultra-trinitron" };
    private static final String[] SHAPES = { "4:3 (TV)", "8:7 (square pixels)", "Stretched", "16:9 (widescreen)" };
    /** SnesDisplayAspect, -1 = stretched, 3 = widescreen; stored by position. */
    private static final int[] SHAPE_VALUES = { 0, 1, -1, 3 };
    /** A port with a wider picture fills the screen with that, and never stretches. */
    private static final int STRETCHED = 2, FULL_VALUE = 4;
    private static final int[] SHAPE_ORDER = { 0, 1, 2 }, WIDE_SHAPE_ORDER = { 0, 1, 3, STRETCHED };
    private static final int[] VOLUMES = { 0, 10, 20, 30, 40, 50, 60, 70, 80, 90, 100 };
    private static final int[] SIZES = { 60, 70, 80, 90, 100, 110, 120, 130, 140 };
    private static final int[] OPACITIES = { 15, 30, 45, 60, 75, 90, 100 };

    private static final int SCRIM = 0x90060A10, PANEL = 0xF2101622, RAIL = 0xFA0C111B, LINE = 0xFF283548,
            CARD = 0xFF161F2E, CARD_SEL = 0xFF1F2C40, TEXT = 0xFFF1F5F9, SUB = 0xFF94A3B8,
            AMBER = 0xFFF59E0B, AMBER_TXT = 0xFFFCD34D, AMBER_BG = 0xFF3A260B, CHIP = 0xFF233044,
            CHIP_TXT = 0xFFCBD5E1, DANGER = 0xFFFCA5A5, DANGER_BG = 0xFF3F161B, INK = 0xFF0B0F17;

    private static final class Row {
        final String id, label, value;
        final boolean selector, confirm;
        Row(String id, String label, String value, boolean selector, boolean confirm) {
            this.id = id; this.label = label; this.value = value;
            this.selector = selector; this.confirm = confirm;
        }
    }

    private final Host host;
    private final Engine engine;
    private final SharedPreferences prefs, controls;
    private final Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG), stroke = new Paint(Paint.ANTI_ALIAS_FLAG),
            text = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final RectF panel = new RectF(), resume = new RectF();
    private int tab;
    private float scroll;
    private String armed;           // row waiting for its second tap
    private long armedUntil;
    private boolean busy;           // a save or load is running
    private float downX, downY, lastY;
    private boolean dragging;

    public GameMenu(Context c, Host host) { this(c, host, new Engine(c)); }

    GameMenu(Context c, Host host, Engine engine) {
        super(c);
        this.host = host;
        this.engine = engine;
        prefs = c.getSharedPreferences("menu", Context.MODE_PRIVATE);
        controls = c.getSharedPreferences("overlay", Context.MODE_PRIVATE);
        fill.setStyle(Paint.Style.FILL);
        stroke.setStyle(Paint.Style.STROKE);
        text.setTypeface(Typeface.DEFAULT_BOLD);
    }

    /** Sends every stored choice. */
    public void applyAll() {
        applyVolume();
        engine.post(SHOW_FPS, prefs.getBoolean("fps", false) ? 1 : 0, null);
        engine.post(SCREEN, shapeValue(shape()), null);
        if (shader() != 0) applyShader(shader());
    }

    public void opened() { armed = null; dragging = false; invalidate(); }

    // ---- choices ----

    private int[] shapes() { return host.hasWidescreen() ? WIDE_SHAPE_ORDER : SHAPE_ORDER; }

    private String shapeName(int s) {
        return s == STRETCHED && host.hasWidescreen() ? "Full screen" : SHAPES[s];
    }

    private int shapeValue(int s) {
        return s == STRETCHED && host.hasWidescreen() ? FULL_VALUE : SHAPE_VALUES[s];
    }

    private int nextShape(int dir) {
        int[] order = shapes();
        int at = 0;
        while (order[at] != shape()) at++;
        return order[(at + dir + order.length) % order.length];
    }

    private int shape() {
        int s = prefs.getInt("shape", 0);
        return s >= 0 && s < (host.hasWidescreen() ? 4 : 3) ? s : 0;
    }

    /** The tabs in the order they are shown. */
    private int[] tabs() {
        return host.hasClock() ? new int[] { 0, 1, 2, 3, TIME, SYSTEM } : new int[] { 0, 1, 2, 3, SYSTEM };
    }

    // The game's clock: seconds of its own calendar, so all of this is in UTC.
    private static final int DAY = 86400;
    private int skipBy() { return Math.max(0, Math.min(prefs.getInt("skip", 2), SKIPS.length - 1)); }
    private int places() { return HOURS.length + 1 + host.clockDays().size(); }
    private int place() { return Math.max(0, Math.min(prefs.getInt("goto", 2), places() - 1)); }

    private String placeName(int at) {
        if (at < HOURS.length) return HOUR_NAMES[at];
        return at == HOURS.length ? "Next Sunday" : host.clockDays().get(at - HOURS.length - 1).name;
    }

    /** When that comes next, or now itself while the days are on. */
    private long placeTime(int at, long now) {
        long today = Math.floorDiv(now, (long) DAY) * DAY;
        if (at < HOURS.length) {
            long then = today + HOURS[at] * 3600L;
            return then > now ? then : then + DAY;
        }
        if (at == HOURS.length) {
            int weekday = (int) Math.floorMod(today / DAY + 4, 7L);   // 1970-01-01 was a Thursday
            return weekday == 0 ? now : today + (7 - weekday) * (long) DAY + 9 * 3600;
        }
        Day day = host.clockDays().get(at - HOURS.length - 1);
        GregorianCalendar c = new GregorianCalendar(TimeZone.getTimeZone("UTC"), Locale.US);
        c.setTimeInMillis(today * 1000);
        int year = c.get(Calendar.YEAR);
        for (int y = year - 1; ; y++) {
            c.clear();
            c.set(y, day.month - 1, day.day);
            if (c.get(Calendar.DAY_OF_MONTH) != day.day) continue;     // February 29
            long first = c.getTimeInMillis() / 1000;
            if (now < first) return first + 9 * 3600;
            if (now < first + day.length * (long) DAY) return now;
        }
    }

    private static String date(long seconds) {
        SimpleDateFormat f = new SimpleDateFormat("EEE MMM d yyyy, h:mm a", Locale.US);
        f.setTimeZone(TimeZone.getTimeZone("UTC"));
        return f.format(new Date(seconds * 1000));
    }

    private void moveClock(int seconds) {
        if (busy) return;
        busy = true;
        engine.await(engine.post(CLOCK_SKIP, seconds, null), ok -> {
            busy = false;
            engine.say(ok ? "The game's clock has changed" : "The game is using its clock, try again");
            // The next frame of the paused loop publishes the new time.
            postInvalidateDelayed(120);
        });
    }

    private static String shaderPath(String name) { return "assets/shaders/" + name + ".glslp"; }

    private boolean has(int shader) { return shader == 0 || engine.hasShader(SHADER_FILES[shader]); }

    private int shader() {
        String name = prefs.getString("shader", "");
        for (int i = 1; i < SHADER_FILES.length; i++) if (SHADER_FILES[i].equals(name) && has(i)) return i;
        return 0;
    }

    private void applyShader(int i) {
        engine.await(engine.post(SHADER, 0, i == 0 ? "" : shaderPath(SHADER_FILES[i])), ok -> {
            if (ok || i == 0) return;
            engine.say(SHADERS[i] + " doesn't run on this phone");
            if (shader() == i) {
                prefs.edit().remove("shader").apply();
                engine.post(SHADER, 0, "");
                invalidate();
            }
        });
    }

    private void applyVolume() {
        engine.post(VOLUME, prefs.getBoolean("mute", false) ? 0 : prefs.getInt("volume", 100), null);
    }

    private int slot() { return Math.max(0, Math.min(prefs.getInt("slot", 0), SLOTS - 1)); }

    private static String onOff(boolean on) { return on ? "On" : "Off"; }

    /** When a slot was saved, or null when it is empty. */
    private String saved(int slot) {
        File f = engine.stateFile(slot);
        return f.isFile() && f.length() > 0
                ? DateFormat.getDateTimeInstance(DateFormat.SHORT, DateFormat.SHORT).format(new Date(f.lastModified())) : null;
    }

    private static Row pick(String id, String label, String value) { return new Row(id, label, value, true, false); }
    private static Row act(String id, String label, String value, boolean confirm) { return new Row(id, label, value, false, confirm); }

    private List<Row> rows() {
        List<Row> r = new ArrayList<>();
        switch (tab) {
            case 0:
                r.add(pick("shape", "Screen shape", shapeName(shape())));
                if (has(1) || has(2) || has(3)) r.add(pick("shader", "Shader", SHADERS[shader()]));
                r.add(pick("fps", "Show FPS", onOff(prefs.getBoolean("fps", false))));
                break;
            case 1:
                r.add(pick("visible", "Touch controls", !controls.contains("visible") ? "Auto"
                        : onOff(controls.getBoolean("visible", true))));
                r.add(pick("size", "Button size", controls.getInt("size", 100) + "%"));
                r.add(pick("opacity", "Button opacity", controls.getInt("opacity", 60) + "%"));
                r.add(pick("haptics", "Vibrate on press", onOff(controls.getBoolean("haptics", true))));
                break;
            case 2:
                r.add(pick("volume", "Volume", prefs.getInt("volume", 100) + "%"));
                r.add(pick("mute", "Mute", onOff(prefs.getBoolean("mute", false))));
                break;
            case 3: {
                String quick = saved(QUICK_SLOT), at = saved(slot());
                r.add(act("quicksave", "Quick save", quick == null ? "Empty" : quick, quick != null));
                r.add(act("quickload", "Quick load", "", true));
                r.add(pick("slot", "Slot", String.valueOf(slot() + 1)));
                r.add(act("save", "Save to slot " + (slot() + 1), at == null ? "Empty" : at, at != null));
                r.add(act("load", "Load slot " + (slot() + 1), "", true));
                break;
            }
            case TIME: {
                long now = engine.clock();
                if (now < 0) { r.add(act("clock", "The game has not started", "", false)); break; }
                r.add(act("clock", "Game time", date(now), false));
                r.add(pick("skip", "Skip by", SKIP_NAMES[skipBy()]));
                r.add(act("skipnow", "Skip", "to " + date(now + SKIPS[skipBy()]), true));
                r.add(pick("goto", "Go to", placeName(place())));
                long then = placeTime(place(), now);
                r.add(act("gotonow", "Go", then == now ? "It is now" : "to " + date(then), then != now));
                r.add(act("realtime", "Back to real time", "", true));
                break;
            }
            default:
                r.add(act("reset", "Reset game", "Unsaved progress is lost", true));
                r.add(act("exit", "Return to launcher", "Unsaved progress is lost", true));
        }
        return r;
    }

    private static int step(int[] values, int cur, int dir, boolean wrap) {
        int at = 0;
        for (int i = 0; i < values.length; i++)
            if (Math.abs(values[i] - cur) < Math.abs(values[at] - cur)) at = i;
        at += dir;
        if (wrap) at = (at + values.length) % values.length;
        else at = Math.max(0, Math.min(at, values.length - 1));
        return values[at];
    }

    private void activate(Row row, int dir) {
        if (row.confirm && !(row.id.equals(armed) && SystemClock.uptimeMillis() < armedUntil)) {
            armed = row.id;
            boolean skips = row.id.equals("skipnow") && SKIPS[skipBy()] > 3600;
            if ((skips || row.id.equals("gotonow")) && host.clockWarning() != null) engine.say(host.clockWarning());
            armedUntil = SystemClock.uptimeMillis() + 3000;
            postInvalidateDelayed(3050);
            invalidate();
            return;
        }
        armed = null;
        SharedPreferences.Editor e = prefs.edit(), c = controls.edit();
        switch (row.id) {
            case "shape": {
                int s = nextShape(dir);
                e.putInt("shape", s).apply();
                engine.post(SCREEN, shapeValue(s), null);
                break;
            }
            case "shader": {
                int s = shader();
                do s = (s + dir + SHADERS.length) % SHADERS.length; while (!has(s));
                e.putString("shader", SHADER_FILES[s]).apply();
                applyShader(s);
                break;
            }
            case "fps": {
                boolean on = !prefs.getBoolean("fps", false);
                e.putBoolean("fps", on).apply();
                engine.post(SHOW_FPS, on ? 1 : 0, null);
                break;
            }
            case "visible": { // Auto, On, Off
                int s = !controls.contains("visible") ? 0 : controls.getBoolean("visible", true) ? 1 : 2;
                s = (s + dir + 3) % 3;
                if (s == 0) c.remove("visible"); else c.putBoolean("visible", s == 1);
                c.apply();
                host.controlsChanged();
                break;
            }
            case "size": case "opacity": {
                boolean size = row.id.equals("size");
                c.putInt(row.id, step(size ? SIZES : OPACITIES, controls.getInt(row.id, size ? 100 : 60), dir, false)).apply();
                host.controlsChanged();
                break;
            }
            case "haptics":
                c.putBoolean("haptics", !controls.getBoolean("haptics", true)).apply();
                host.controlsChanged();
                break;
            case "volume":
                e.putInt("volume", step(VOLUMES, prefs.getInt("volume", 100), dir, true)).apply();
                applyVolume();
                break;
            case "mute":
                e.putBoolean("mute", !prefs.getBoolean("mute", false)).apply();
                applyVolume();
                break;
            case "slot":
                e.putInt("slot", (slot() + dir + SLOTS) % SLOTS).apply();
                break;
            case "skip": e.putInt("skip", (skipBy() + dir + SKIPS.length) % SKIPS.length).apply(); break;
            case "goto": e.putInt("goto", (place() + dir + places()) % places()).apply(); break;
            case "skipnow": moveClock(SKIPS[skipBy()]); break;
            case "gotonow": {
                long now = engine.clock(), then = placeTime(place(), now);
                if (then > now) moveClock((int) (then - now));
                break;
            }
            case "realtime": moveClock(0); break;
            case "quicksave": state(true, QUICK_SLOT, "Quick save"); break;
            case "quickload": state(false, QUICK_SLOT, "Quick save"); break;
            case "save": state(true, slot(), "Slot " + (slot() + 1)); break;
            case "load": state(false, slot(), "Slot " + (slot() + 1)); break;
            case "reset":
                engine.post(RESET, 0, null);
                host.resumeGame();
                return;
            case "exit": host.quitGame(); return;
        }
        invalidate();
    }

    private void state(boolean save, int slot, String name) {
        if (busy) return;
        if (!save && saved(slot) == null) { engine.say(name + " is empty"); return; }
        busy = true;
        engine.await(engine.post(save ? SAVE_STATE : LOAD_STATE, slot, null), ok -> {
            busy = false;
            engine.say(name + (ok ? (save ? " saved" : " loaded") : (save ? " could not be saved" : " could not be loaded")));
            if (ok && !save) host.resumeGame();
            invalidate();
        });
    }

    // ---- layout ----

    @Override
    protected void onSizeChanged(int w, int h, int ow, int oh) {
        if (h > w) panel.set(w * 0.03f, h * 0.05f, w * 0.97f, h * 0.80f);
        else panel.set(w * 0.10f, h * 0.06f, w * 0.90f, h * 0.94f);
    }

    private float pad() { return panel.width() * 0.022f; }
    private float divider() { return panel.left + panel.width() * 0.24f; }
    private float bodyTop() { return panel.top + panel.height() * 0.13f; }
    private float bodyBottom() { return panel.bottom - panel.height() * 0.075f; }
    private float tabHeight() { return (bodyBottom() - bodyTop()) / tabs().length; }
    private float rowHeight() { return (bodyBottom() - bodyTop()) / 5f; }
    private float maxScroll(int count) { return Math.max(0, count * rowHeight() - (bodyBottom() - bodyTop())); }

    /** The value's box, from the row's own card. */
    private RectF valueBox(RectF card, String value, float size) {
        float w = width(value, size) + pad() * 1.4f, h = Math.min(card.height() * 0.7f, size * 2.1f);
        return new RectF(card.right - pad() * 0.6f - w, card.centerY() - h / 2, card.right - pad() * 0.6f, card.centerY() + h / 2);
    }
    private RectF card(int i) {
        float h = rowHeight(), top = bodyTop() + h * i - scroll;
        return new RectF(divider() + pad() * 0.8f, top + h * 0.06f, panel.right - pad(), top + h * 0.94f);
    }
    private float rowText() { return Math.min(rowHeight() * 0.33f, panel.width() * 0.034f); }
    private String shown(Row r) { return r.selector ? "<  " + r.value + "  >" : r.value; }
    private float valueSize(RectF card, String value) { return fit(value, rowText() * 0.88f, card.width() * 0.52f); }

    // ---- touch ----

    @Override
    public boolean onTouchEvent(MotionEvent e) {
        float x = e.getX(), y = e.getY();
        switch (e.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                downX = x; downY = lastY = y; dragging = false;
                break;
            case MotionEvent.ACTION_MOVE:
                if (!dragging && downX > divider() && Math.abs(y - downY) > rowHeight() * 0.25f) dragging = true;
                if (dragging) {
                    scroll = Math.max(0, Math.min(scroll - (y - lastY), maxScroll(rows().size())));
                    invalidate();
                }
                lastY = y;
                break;
            case MotionEvent.ACTION_UP:
                if (!dragging && Math.hypot(x - downX, y - downY) < rowHeight() * 0.5f) tap(x, y);
                break;
        }
        return true; // nothing reaches the pad behind the menu
    }

    private void tap(float x, float y) {
        float slack = pad();
        if (x > resume.left - slack && x < resume.right + slack && y > resume.top - slack && y < resume.bottom + slack) {
            host.resumeGame();
            return;
        }
        if (!panel.contains(x, y)) { host.resumeGame(); return; }
        if (y < bodyTop() || y >= bodyBottom()) return;
        if (x < divider()) {
            tab = tabs()[Math.min(tabs().length - 1, (int) ((y - bodyTop()) / tabHeight()))];
            scroll = 0;
            armed = null;
            invalidate();
            return;
        }
        List<Row> rows = rows();
        int i = (int) ((y - bodyTop() + scroll) / rowHeight());
        if (i < 0 || i >= rows.size()) return;
        Row row = rows.get(i);
        RectF card = card(i);
        boolean back = false;
        if (row.selector) {
            RectF box = valueBox(card, shown(row), valueSize(card, shown(row)));
            back = x >= box.left - slack && x < box.centerX();
        }
        activate(row, back ? -1 : 1);
    }

    // ---- drawing ----

    private float width(String s, float size) { text.setTextSize(size); return text.measureText(s); }

    private float fit(String s, float size, float room) {
        float w = width(s, size);
        return w > room ? size * room / w : size;
    }

    /** align 0 left, 1 centre, 2 right; cy = vertical centre. */
    private void write(Canvas c, String s, float x, float cy, float size, int align, int color) {
        float w = width(s, size);
        text.setColor(color);
        c.drawText(s, align == 0 ? x : align == 1 ? x - w / 2 : x - w, cy - (text.ascent() + text.descent()) / 2, text);
    }

    private void box(Canvas c, RectF r, float radius, int color, int border, float line) {
        fill.setColor(color);
        c.drawRoundRect(r, radius, radius, fill);
        if (border == 0) return;
        stroke.setColor(border);
        stroke.setStrokeWidth(line);
        c.drawRoundRect(r, radius, radius, stroke);
    }

    @Override
    protected void onDraw(Canvas c) {
        c.drawColor(SCRIM);
        float d = getResources().getDisplayMetrics().density, pad = pad(), rad = panel.height() * 0.035f;
        float top = bodyTop(), bottom = bodyBottom();
        box(c, panel, rad, PANEL, LINE, d);

        // Header: name on the left, Resume on the right.
        float cy = (panel.top + top) / 2, size = Math.min(panel.height() * 0.055f, panel.width() * 0.04f);
        String name = host.title();
        size = fit(name, size, panel.width() * 0.5f);
        write(c, name, panel.left + pad, cy, size, 0, TEXT);
        float nameW = width(name, size), small = size * 0.62f;
        String version = "v" + host.version();
        RectF chip = new RectF(panel.left + pad * 1.7f + nameW, cy - small, panel.left + pad * 2.6f + nameW + width(version, small), cy + small);
        box(c, chip, small * 0.5f, CHIP, 0, 0);
        write(c, version, chip.centerX(), cy, small, 1, SUB);
        float bs = size * 0.82f;
        resume.set(panel.right - pad * 2.8f - width("Resume", bs), cy - bs * 1.1f, panel.right - pad, cy + bs * 1.1f);
        box(c, resume, bs * 0.6f, AMBER, 0, 0);
        write(c, "Resume", resume.centerX(), cy, bs, 1, INK);

        // Tabs.
        float railR = divider() - pad * 0.15f;
        box(c, new RectF(panel.left + pad * 0.5f, top, railR, bottom), rad * 0.5f, RAIL, 0, 0);
        float th = tabHeight();
        int[] tabs = tabs();
        for (int i = 0; i < tabs.length; i++) {
            RectF t = new RectF(panel.left + pad * 0.8f, top + i * th + th * 0.05f, railR - pad * 0.3f, top + (i + 1) * th - th * 0.05f);
            boolean on = tabs[i] == tab;
            if (on) box(c, t, rad * 0.5f, CARD_SEL, AMBER, 1.5f * d);
            float icon = Math.min(th * 0.42f, t.width() * 0.2f), ix = t.left + pad * 0.6f + icon / 2;
            drawIcon(c, tabs[i], ix, t.centerY(), icon, on ? AMBER_TXT : SUB);
            float lx = ix + icon / 2 + pad * 0.5f;
            write(c, TABS[tabs[i]], lx, t.centerY(), fit("Controls", th * 0.36f, t.right - lx - pad * 0.3f), 0, on ? TEXT : SUB);
        }

        // Rows.
        List<Row> rows = rows();
        float max = maxScroll(rows.size());
        scroll = Math.max(0, Math.min(scroll, max));
        int state = c.save();
        c.clipRect(divider(), top, panel.right, bottom);
        for (int i = 0; i < rows.size(); i++) {
            Row row = rows.get(i);
            RectF card = card(i);
            if (card.bottom < top || card.top > bottom) continue;
            boolean asking = row.id.equals(armed) && SystemClock.uptimeMillis() < armedUntil;
            float r = card.height() * 0.24f;
            box(c, card, r, CARD, asking ? DANGER : LINE, asking ? 1.5f * d : d);
            float right = card.right - pad * 0.6f;
            String value = shown(row);
            if (!value.isEmpty()) {
                float vs = valueSize(card, value);
                RectF b = valueBox(card, value, vs);
                if (row.selector) box(c, b, b.height() * 0.32f, AMBER_BG, AMBER, d);
                else box(c, b, b.height() * 0.32f, row.confirm ? DANGER_BG : CHIP, 0, 0);
                write(c, value, b.centerX(), b.centerY(), vs, 1, row.selector ? AMBER_TXT : row.confirm ? DANGER : CHIP_TXT);
                right = b.left - pad * 0.5f;
            }
            String label = asking ? "Tap again: " + row.label : row.label;
            float x = card.left + pad;
            write(c, label, x, card.centerY(), fit(label, rowText(), right - x), 0, asking ? DANGER : TEXT);
        }
        c.restoreToCount(state);
        if (max > 0) {
            float x = panel.right - pad * 0.45f, h = bottom - top, thumb = h * h / (rows.size() * rowHeight());
            float y = top + (h - thumb) * scroll / max;
            box(c, new RectF(x - d, top, x + d, bottom), d, LINE, 0, 0);
            box(c, new RectF(x - d, y, x + d, y + thumb), d, AMBER, 0, 0);
        }

        float fs = panel.height() * 0.034f, fy = (bottom + panel.bottom) / 2;
        write(c, max > 0 ? "Tap to change, drag to scroll" : "Tap to change", panel.left + pad, fy, fs, 0, SUB);
        write(c, "Game paused", panel.right - pad, fy, fs, 2, SUB);
    }

    private void drawIcon(Canvas c, int which, float x, float y, float s, int color) {
        stroke.setColor(color);
        stroke.setStrokeWidth(Math.max(2, s * 0.09f));
        fill.setColor(color);
        float u = s / 2;
        Path p = new Path();
        switch (which) {
            case 0: // monitor
                c.drawRect(x - u, y - u * 0.8f, x + u, y + u * 0.55f, stroke);
                c.drawLine(x, y + u * 0.55f, x, y + u, stroke);
                c.drawLine(x - u * 0.55f, y + u, x + u * 0.55f, y + u, stroke);
                break;
            case 1: // gamepad
                c.drawRoundRect(new RectF(x - u, y - u * 0.62f, x + u, y + u * 0.62f), u * 0.6f, u * 0.6f, stroke);
                c.drawLine(x - u * 0.7f, y, x - u * 0.26f, y, stroke);
                c.drawLine(x - u * 0.48f, y - u * 0.22f, x - u * 0.48f, y + u * 0.22f, stroke);
                c.drawCircle(x + u * 0.38f, y + u * 0.14f, u * 0.12f, fill);
                c.drawCircle(x + u * 0.64f, y - u * 0.16f, u * 0.12f, fill);
                break;
            case 2: // speaker
                p.moveTo(x - u, y - u * 0.35f);
                p.lineTo(x - u * 0.35f, y - u * 0.35f);
                p.lineTo(x + u * 0.2f, y - u * 0.85f);
                p.lineTo(x + u * 0.2f, y + u * 0.85f);
                p.lineTo(x - u * 0.35f, y + u * 0.35f);
                p.lineTo(x - u, y + u * 0.35f);
                p.close();
                c.drawPath(p, stroke);
                c.drawArc(new RectF(x + u * 0.1f, y - u * 0.5f, x + u * 0.9f, y + u * 0.5f), -50, 100, false, stroke);
                break;
            case 3: // floppy
                c.drawRect(x - u, y - u, x + u, y + u, stroke);
                c.drawRect(x - u * 0.45f, y - u, x + u * 0.45f, y - u * 0.25f, stroke);
                c.drawRect(x - u * 0.55f, y + u * 0.15f, x + u * 0.55f, y + u, stroke);
                break;
            case TIME: // clock
                c.drawCircle(x, y, u * 0.95f, stroke);
                c.drawLine(x, y, x, y - u * 0.6f, stroke);
                c.drawLine(x, y, x + u * 0.45f, y + u * 0.2f, stroke);
                break;
            default: // gear
                c.drawCircle(x, y, u * 0.42f, stroke);
                for (int i = 0; i < 8; i++) {
                    float cos = (float) Math.cos(i * Math.PI / 4), sin = (float) Math.sin(i * Math.PI / 4);
                    c.drawLine(x + cos * u * 0.62f, y + sin * u * 0.62f, x + cos * u, y + sin * u, stroke);
                }
        }
    }
}
