package io.snesrecomp.menu;

import android.content.Context;
import android.content.SharedPreferences;
import android.media.AudioDeviceCallback;
import android.media.AudioDeviceInfo;
import android.media.AudioManager;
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
import java.util.ArrayList;
import java.util.Date;
import java.util.List;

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
        /** The port reports its effects (SoundTimingFrame): offer the readout. */
        default boolean hasSoundTiming() { return false; }
        /** A music pack is installed: offer the recordings or the game's own music. */
        default boolean hasMusicPack() { return false; }
        /** What the game's Mode 7 scenes are called, to offer them at the
         *  screen's resolution ("World map"), or null. */
        default String mode7Name() { return null; }
        /** What their sky (rows under a 2x2 mosaic) and their sprites are called,
         *  to offer each separately, or null. */
        default String mode7SkyName() { return null; }
        default String mode7SpritesName() { return null; }
        /** The file with replacement art for them (docs/GPU_HD_MODE7.md), ""
         *  when the player hasn't added it, or null when there is no such art.
         *  With "" the menu shows nothing of all this, and the scenes stay as
         *  the console drew them. */
        default String mode7Art() { return null; }
    }

    /** The menu's way to the engine and the player; tests replace it. */
    static class Engine {
        private final Context context;
        private final Handler ui = new Handler(Looper.getMainLooper());
        Engine(Context c) { context = c; }

        int post(int command, int value, String text) { return nativePost(command, value, text); }

        /** Runs then.done(true or false) once the emulation thread has answered. */
        void await(int sequence, Done then) { poll(sequence, then, 0); }

        private void poll(int sequence, Done then, int tries) {
            int result = nativeResult(sequence);
            if (result < 0 && tries < 200) ui.postDelayed(() -> poll(sequence, then, tries + 1), 25);
            else then.done(result == 1);
        }

        File stateFile(int slot) {
            String path = nativeStatePath(slot);
            return path.startsWith("/") ? new File(path) : new File(context.getFilesDir(), path);
        }

        /** Where the sound goes, for the timing readout. */
        String output() {
            AudioManager m = (AudioManager) context.getSystemService(Context.AUDIO_SERVICE);
            String name = "SPEAKER";
            for (AudioDeviceInfo d : m.getDevices(AudioManager.GET_DEVICES_OUTPUTS)) {
                switch (d.getType()) {
                    case AudioDeviceInfo.TYPE_BLUETOOTH_A2DP: case AudioDeviceInfo.TYPE_HEARING_AID:
                    case 26: case 27: // TYPE_BLE_HEADSET, TYPE_BLE_SPEAKER (API 31)
                        return "BLUETOOTH";
                    case AudioDeviceInfo.TYPE_WIRED_HEADPHONES: case AudioDeviceInfo.TYPE_WIRED_HEADSET:
                    case AudioDeviceInfo.TYPE_USB_HEADSET: case AudioDeviceInfo.TYPE_USB_DEVICE:
                        name = "WIRED";
                }
            }
            return name;
        }

        void say(String text) { Toast.makeText(context, text, Toast.LENGTH_SHORT).show(); }
    }

    // runner/src/desktop/android_menu.c
    private static native int nativePost(int command, int value, String text);
    private static native int nativeResult(int sequence);
    private static native String nativeStatePath(int slot);

    // SnesAndroidCommand (runner/src/desktop/android_host.h)
    static final int SAVE_STATE = 0, LOAD_STATE = 1, RESET = 2, SPEED = 3, VOLUME = 4, SHOW_FPS = 5,
            SCREEN = 6, SHADER = 7, SOUND_TIMING = 8, AUDIO_OUTPUT = 9, MUSIC = 10, MODE7 = 11;
    /** SNES_SAVESTATE_SLOTS: slots 0 to 11, and the quick slot after them. */
    private static final int SLOTS = 12, QUICK_SLOT = 12;

    private static final String[] TABS = { "Display", "Controls", "Audio", "Gameplay", "Saves", "System" };
    private static final String[] SHADERS = { "Off", "Sharp Shimmerless", "CRT Easymode", "CRT GDV Trinitron" };
    /** runner/assets/shaders; stored by name, so the list can change. */
    private static final String[] SHADER_FILES = { "", "sharp-shimmerless", "crt-easymode", "crt-gdv-mini-ultra-trinitron" };
    private static final String[] SHAPES = { "4:3 (TV)", "8:7 (square pixels)", "Stretched", "16:9 (widescreen)" };
    /** SnesDisplayAspect, -1 = stretched, 3 = widescreen; stored by position. */
    private static final int[] SHAPE_VALUES = { 0, 1, -1, 3 };
    private static final int[] SPEEDS = { 1, 2, 3, 4 };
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
    private int tab, speed = 1;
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

    /** Sends every stored choice; speed always starts at normal. */
    public void applyAll() {
        applyVolume();
        engine.post(SHOW_FPS, prefs.getBoolean("fps", false) ? 1 : 0, null);
        engine.post(SCREEN, SHAPE_VALUES[shape()], null);
        if (shader() != 0) applyShader(shader());
        applyMode7();
        applyTiming();
        applyMusic();
    }

    // ---- sound output ----

    /** Android needs a moment to move the sound; until then a new stream is slow. */
    private static final int OUTPUT_SETTLES_MS = 1500;
    private String output;
    private final Runnable outputChanged = this::outputChanged;

    private void outputChanged() {
        String now = engine.output();
        if (now.equals(output)) return;
        output = now;
        engine.post(AUDIO_OUTPUT, 0, now);
    }

    private final AudioDeviceCallback outputs = new AudioDeviceCallback() {
        @Override public void onAudioDevicesAdded(AudioDeviceInfo[] d) { settle(); }
        @Override public void onAudioDevicesRemoved(AudioDeviceInfo[] d) { settle(); }
        private void settle() {
            removeCallbacks(outputChanged);
            postDelayed(outputChanged, OUTPUT_SETTLES_MS);
        }
    };

    @Override
    protected void onAttachedToWindow() {
        super.onAttachedToWindow();
        output = engine.output();
        getContext().getSystemService(AudioManager.class).registerAudioDeviceCallback(outputs, null);
    }

    @Override
    protected void onDetachedFromWindow() {
        getContext().getSystemService(AudioManager.class).unregisterAudioDeviceCallback(outputs);
        removeCallbacks(outputChanged);
        super.onDetachedFromWindow();
    }

    public void opened() { applyTiming(); armed = null; dragging = false; invalidate(); }

    // ---- choices ----

    private int shapes() { return host.hasWidescreen() ? SHAPES.length : SHAPES.length - 1; }

    private int shape() {
        int s = prefs.getInt("shape", 0);
        return s >= 0 && s < shapes() ? s : 0;
    }

    private int shader() {
        String name = prefs.getString("shader", "");
        for (int i = 0; i < SHADER_FILES.length; i++) if (SHADER_FILES[i].equals(name)) return i;
        return 0;
    }

    private void applyShader(int i) {
        String path = i == 0 ? "" : "assets/shaders/" + SHADER_FILES[i] + ".glslp";
        engine.await(engine.post(SHADER, 0, path), ok -> {
            if (ok) return;
            engine.say(SHADERS[i] + " doesn't run on this phone");
            if (i != 0 && shader() == i) {
                prefs.edit().remove("shader").apply();
                engine.post(SHADER, 0, "");
                invalidate();
            }
        });
    }

    private static final String[] MAPS = { "Vanilla", "Smooth", "Sharp", "Sharp+", "Sharp++", "Sharp+++" };
    private static final String[] MAP_HELP = {
            "Vanilla: the original SNES picture.",
            "Smooth: the original art, drawn at your phone's resolution.",
            "Sharp: Smooth, with crisper art and stronger contrast.",
            "Sharp+: Sharp, but gentler on grass, sand and water.",
            "Sharp++: Sharp+, with the grass softer still.",
            "Sharp+++: Sharp++, with softer mountains too." };

    private static final String[] PARTS = { "Vanilla", "Smooth", "Sharp" };
    private static final String[] SKIES = { "Vanilla", "Smooth", "Sharp", "Smooth+", "Smooth++", "Smooth+++" };
    /** The order they are offered in; Sharp needs the art and comes last. */
    private static final int[] SKY_ORDER = { 0, 1, 3, 4, 5, 2 };
    private static final String[] SKY_HELP = {
            "Vanilla: the original SNES picture.",
            "Smooth: clean beams of light in place of blocks.",
            "Sharp: Smooth, with stronger contrast.",
            "Smooth+: Smooth, without the steps in the beams.",
            "Smooth++: long, even beams that keep their detail.",
            "Smooth+++: the softest beams." };
    private static final String[] SPRITE_HELP = {
            "Vanilla: the original pixels.",
            "Smooth: the same colours, with rounded corners.",
            "Sharp: the original pixels, with deeper shading." };

    private boolean hasArt() { String a = host.mode7Art(); return a != null && !a.isEmpty(); }

    /** Whether there is anything to choose: not while the art is still to be added. */
    private boolean hasMaps() { return host.mode7Name() != null && !"".equals(host.mode7Art()); }

    /** The chosen one of MAPS. Without the art it is Vanilla until that is back. */
    private int mode7() {
        if (!hasMaps()) return 0;
        int chosen = prefs.getInt("mode7Look", prefs.getBoolean("mode7", false) ? 1 : 0);
        return Math.min(chosen, hasArt() ? MAPS.length - 1 : 1);
    }

    /** The chosen one of SKIES for "mode7Sky", or of PARTS for "mode7Sprites". */
    private int part(String key) {
        boolean sky = key.equals("mode7Sky");
        if (!hasMaps() || (sky ? host.mode7SkyName() : host.mode7SpritesName()) == null) return 0;
        int chosen = Math.min(prefs.getInt(key, 0), (sky ? SKIES : PARTS).length - 1);
        return chosen == 2 && !hasArt() ? 1 : chosen;
    }

    private void setMode7(int look) { prefs.edit().putInt("mode7Look", look).remove("mode7").apply(); }

    private void applyMode7() {
        if (host.mode7Name() == null) return;
        final int look = mode7(), sky = part("mode7Sky"), sprites = part("mode7Sprites");
        final boolean art = look >= 2 || sky == 2 || sprites >= 2;
        engine.await(engine.post(MODE7, look | sky << 4 | sprites << 8, art ? host.mode7Art() : null), ok -> {
            if (ok || (look | sky | sprites) == 0) return;
            engine.say(host.mode7Name() + ": " + (art ? "Sharp" : "Smooth") + " doesn't run on this phone");
            final int most = art ? 1 : 0;
            setMode7(Math.min(look, most));
            prefs.edit().putInt("mode7Sky", !art ? 0 : sky == 2 ? 1 : sky).putInt("mode7Sprites", Math.min(sprites, most)).apply();
            if (art) applyMode7();
            invalidate();
        });
    }

    /** The line at the bottom: what the choice last changed does. */
    private String help() {
        if (tab != 0 || !hasMaps()) return null;
        if (helpRow.equals("mode7Sky")) return host.mode7SkyName() + " \u2013 " + SKY_HELP[part(helpRow)];
        if (helpRow.equals("mode7Sprites")) return host.mode7SpritesName() + " \u2013 " + SPRITE_HELP[part(helpRow)];
        return host.mode7Name() + " \u2013 " + MAP_HELP[mode7()];
    }
    private String helpRow = "mode7";

    private void applyVolume() {
        engine.post(VOLUME, prefs.getBoolean("mute", false) ? 0 : prefs.getInt("volume", 100), null);
    }

    private boolean timing() { return host.hasSoundTiming() && prefs.getBoolean("timing", false); }

    private void applyTiming() {
        if (host.hasSoundTiming()) engine.post(SOUND_TIMING, timing() ? 1 : 0, engine.output());
    }

    private boolean recordings() { return prefs.getBoolean("recordings", true); }

    private void applyMusic() {
        if (host.hasMusicPack()) engine.post(MUSIC, recordings() ? 1 : 0, null);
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
                r.add(pick("shape", "Screen shape", SHAPES[shape()]));
                r.add(pick("shader", "Shader", SHADERS[shader()]));
                if (hasMaps()) {
                    r.add(pick("mode7", host.mode7Name(), MAPS[mode7()]));
                    if (host.mode7SkyName() != null) r.add(pick("mode7Sky", host.mode7SkyName(), SKIES[part("mode7Sky")]));
                    if (host.mode7SpritesName() != null) r.add(pick("mode7Sprites", host.mode7SpritesName(), PARTS[part("mode7Sprites")]));
                }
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
                if (host.hasMusicPack()) r.add(pick("music", "Music", recordings() ? "MSU-1" : "Original"));
                if (host.hasSoundTiming()) r.add(pick("timing", "Sound timing test", onOff(timing())));
                break;
            case 3:
                r.add(pick("speed", "Game speed", speed == 1 ? "Normal" : speed + "x"));
                break;
            case 4: {
                String quick = saved(QUICK_SLOT), at = saved(slot());
                r.add(act("quicksave", "Quick save", quick == null ? "Empty" : quick, quick != null));
                r.add(act("quickload", "Quick load", "", true));
                r.add(pick("slot", "Slot", String.valueOf(slot() + 1)));
                r.add(act("save", "Save to slot " + (slot() + 1), at == null ? "Empty" : at, at != null));
                r.add(act("load", "Load slot " + (slot() + 1), "", true));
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
            armedUntil = SystemClock.uptimeMillis() + 3000;
            postInvalidateDelayed(3050);
            invalidate();
            return;
        }
        armed = null;
        SharedPreferences.Editor e = prefs.edit(), c = controls.edit();
        switch (row.id) {
            case "shape": {
                int s = (shape() + dir + shapes()) % shapes();
                e.putInt("shape", s).apply();
                engine.post(SCREEN, SHAPE_VALUES[s], null);
                break;
            }
            case "shader": {
                int f = (shader() + dir + SHADERS.length) % SHADERS.length;
                e.putString("shader", SHADER_FILES[f]).apply();
                applyShader(f);
                break;
            }
            case "mode7": {
                int looks = hasArt() ? MAPS.length : 2;
                setMode7((mode7() + dir + looks) % looks);
                helpRow = "mode7";
                applyMode7();
                break;
            }
            case "mode7Sky": {
                int looks = SKY_ORDER.length - (hasArt() ? 0 : 1), at = 0;
                while (SKY_ORDER[at] != part(row.id)) at++;
                e.putInt(row.id, SKY_ORDER[(at + dir + looks) % looks]).apply();
                helpRow = row.id;
                applyMode7();
                break;
            }
            case "mode7Sprites": {
                int looks = hasArt() ? PARTS.length : 2;
                e.putInt(row.id, (part(row.id) + dir + looks) % looks).apply();
                helpRow = row.id;
                applyMode7();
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
            case "music":
                e.putBoolean("recordings", !recordings()).apply();
                applyMusic();
                break;
            case "timing":
                e.putBoolean("timing", !timing()).apply();
                applyTiming();
                break;
            case "speed":
                speed = step(SPEEDS, speed, dir, true);
                engine.post(SPEED, speed, null);
                break;
            case "slot":
                e.putInt("slot", (slot() + dir + SLOTS) % SLOTS).apply();
                break;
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
    private float tabHeight() { return (bodyBottom() - bodyTop()) / TABS.length; }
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
            tab = Math.min(TABS.length - 1, (int) ((y - bodyTop()) / tabHeight()));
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
        for (int i = 0; i < TABS.length; i++) {
            RectF t = new RectF(panel.left + pad * 0.8f, top + i * th + th * 0.05f, railR - pad * 0.3f, top + (i + 1) * th - th * 0.05f);
            boolean on = i == tab;
            if (on) box(c, t, rad * 0.5f, CARD_SEL, AMBER, 1.5f * d);
            float icon = Math.min(th * 0.42f, t.width() * 0.2f), ix = t.left + pad * 0.6f + icon / 2;
            drawIcon(c, i, ix, t.centerY(), icon, on ? AMBER_TXT : SUB);
            float lx = ix + icon / 2 + pad * 0.5f;
            write(c, TABS[i], lx, t.centerY(), fit("Gameplay", th * 0.36f, t.right - lx - pad * 0.3f), 0, on ? TEXT : SUB);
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
        String help = help();
        if (help != null) {
            fs = panel.height() * 0.04f;
            write(c, help, panel.left + pad, fy, fit(help, fs, panel.width() - 2 * pad), 0, AMBER_TXT);
            return;
        }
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
            case 3: // play
                p.moveTo(x - u * 0.55f, y - u);
                p.lineTo(x + u * 0.85f, y);
                p.lineTo(x - u * 0.55f, y + u);
                p.close();
                c.drawPath(p, stroke);
                break;
            case 4: // floppy
                c.drawRect(x - u, y - u, x + u, y + u, stroke);
                c.drawRect(x - u * 0.45f, y - u, x + u * 0.45f, y - u * 0.25f, stroke);
                c.drawRect(x - u * 0.55f, y + u * 0.15f, x + u * 0.55f, y + u, stroke);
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
