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
import java.text.SimpleDateFormat;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Calendar;
import java.util.Date;
import java.util.GregorianCalendar;
import java.util.List;
import java.util.Locale;
import java.util.TimeZone;

/**
 * The in-game menu shared by our ports (snesrecomp docs/APP_MENU.md): a drawer with tabs on the left and rows on the right,
 * after the author's Metal Max Returns app. The game is paused while it is
 * open, and keeps being drawn, so a shader or an aspect ratio shows at once.
 *
 * A row with "&lt; value &gt;" steps forward when tapped, and back when the left
 * half of the value is tapped. Rows that lose something ask for a second tap.
 *
 * Choices live in the "menu" preferences (touch controls in "overlay") and are sent to the engine when the game starts.
 */
public class GameMenu extends View {
    interface Done { void done(boolean ok); }

    /** What the title's game activity provides. */
    public interface Host {
        String title();
        String version();
        /** The menu changed the "overlay" preferences: apply them to the pad. */
        void controlsChanged();
        /** Forget where the player moved touch buttons; controlsChanged() follows. */
        default void resetPlaces() { }
        /** Hide the menu and unpause. */
        void resumeGame();
        void quitGame();
        /** The port draws a wider picture itself: offer it as an aspect ratio. */
        default boolean hasWidescreen() { return false; }
        /** Its wider picture can also take the screen's own shape. */
        default boolean hasFullScreen() { return false; }
        /** Offer to stretch the 4:3 picture over the whole screen. */
        default boolean hasStretched() { return true; }
        /** The port reports its effects (SoundTimingFrame): offer the readout. */
        default boolean hasSoundTiming() { return false; }
        /** The title draws a map of the area with a button of its own: offer it. */
        default boolean hasAreaMap() { return false; }
        /** The title has a button that reports a moment: offer to hide it. */
        default boolean hasReports() { return false; }
        /** A music pack is installed: offer the recordings or the game's own music. */
        default boolean hasMusicPack() { return false; }
        /** The player's pack, whose settings are the Enhancements tab (MenuPack), or
         *  null. Without it there is no trace of them here. */
        default File pack() { return null; }
        /** More packs, whose settings are all for the title itself. */
        default File[] titlePacks() { return new File[0]; }
        /** The choice of a setting the pack has for the title itself ("own"). */
        default void packSetting(String key, int value) { }
        /** Choices of the title itself (tweaks, extras): the Game tab. */
        default List<Option> gameOptions() { return new ArrayList<>(); }
        /** One of them, by its place in the choices: at the start and after each change. */
        default void gameOption(String key, int choice) { }
        /** What the game rumbles for (docs/RUMBLE.md), in the order of its event bits. */
        default String[] rumbleEvents() { return new String[0]; }
        /** Strength 0 (off) to 3, and a bit for each event that is on. */
        default void rumble(int level, int events) { }
        /** Let the player feel the strength just chosen. */
        default void rumblePreview() { }
        /** The title gives a map of the area for the corner of the picture. */
        default boolean hasCornerMap() { return false; }
        /** The corner map's choices changed, or the shape of the picture did. */
        default void cornerMapChanged() { }
        /** The title fades and loads in silence: offer to skip that. */
        default boolean hasFastTransitions() { return false; }
        /** The cartridge has a clock the game waits on: offer to move it forward. */
        default boolean hasClock() { return false; }
        /** Days worth going to, by the calendar of the game. */
        default List<Day> clockDays() { return new ArrayList<>(); }
        /** Shown before a skip of an hour or more; null = nothing to say. */
        default String clockWarning() { return null; }
    }

    /** A choice of the title's own; its value is kept as "game." + key. */
    public static final class Option {
        final String key, name, help;
        final String[] choices;
        final int first;
        /** first = the choice before the player makes one; help = one line, or null. */
        public Option(String key, String name, String help, int first, String... choices) {
            this.key = key; this.name = name; this.help = help; this.first = first; this.choices = choices;
        }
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
    private static native long nativeClock();
    private static native String nativeStatePath(int slot);

    // SnesAndroidCommand (runner/src/desktop/android_host.h)
    static final int SAVE_STATE = 0, LOAD_STATE = 1, RESET = 2, SPEED = 3, VOLUME = 4, SHOW_FPS = 5,
            SCREEN = 6, SHADER = 7, SOUND_TIMING = 8, AUDIO_OUTPUT = 9, MUSIC = 10, MODE7 = 11, CLOCK_SKIP = 40, FAST_TRANSITIONS = 41;
    /** SNES_SAVESTATE_SLOTS: slots 0 to 11, and the quick slot after them. */
    private static final int SLOTS = 12, QUICK_SLOT = 12;

    private static final String[] TABS = { "Display", "Enhancements", "Controls", "Audio", "Saves", "System", "Time", "Game" };
    private static final int DISPLAY = 0, ENHANCEMENTS = 1, CONTROLS = 2, AUDIO = 3, SAVES = 4, SYSTEM = 5, TIME = 6, GAME = 7;
    /** The most any tab has without a pack; the rows are as high as these need. */
    private static final int ROWS = 6;
    private static final String[] SKIP_NAMES = { "10 minutes", "50 minutes", "1 hour", "6 hours", "1 day", "1 week", "30 days" };
    private static final int[] SKIPS = { 600, 3000, 3600, 21600, 86400, 604800, 2592000 };
    private static final String[] HOUR_NAMES = { "Morning (9 AM)", "Noon", "Evening (6 PM)", "Night (9 PM)" };
    private static final int[] HOURS = { 9, 12, 18, 21 };
    private static final String[] SHADERS = { "Off", "Sharp Shimmerless", "CRT Easymode", "CRT GDV Trinitron" };
    /** runner/assets/shaders; stored by name, so the list can change. */
    private static final String[] SHADER_FILES = { "", "sharp-shimmerless", "crt-easymode", "crt-gdv-mini-ultra-trinitron" };
    private static final String[] SHAPES = { "4:3 (TV)", "8:7 (square pixels)", "Stretched", "16:9 (widescreen)", "Full screen" };
    /** SnesDisplayAspect, -1 = stretched, 3 = widescreen, 4 = the screen's shape; stored by position. */
    private static final int[] SHAPE_VALUES = { 0, 1, -1, 3, 4 };
    private static final int[] SPEEDS = { 1, 2, 3, 4 };
    private static final int[] VOLUMES = { 0, 10, 20, 30, 40, 50, 60, 70, 80, 90, 100 };
    private static final int[] SIZES = { 60, 70, 80, 90, 100, 110, 120, 130, 140 };
    private static final String[] TICKS = { "Off", "Light", "Medium", "Strong" };
    private static final String[] RUMBLES = { "Off", "Soft", "Standard", "Strong" };
    private static final String[] MAPS = { "Off", "Small", "Medium", "Large" };
    private static final int[] OPACITIES = { 15, 30, 45, 60, 75, 90, 100 };

    private static final int SCRIM = 0x90060A10, PANEL = 0xF2101622, RAIL = 0xFA0C111B, LINE = 0xFF283548,
            CARD = 0xFF161F2E, CARD_SEL = 0xFF1F2C40, TEXT = 0xFFF1F5F9, SUB = 0xFF94A3B8,
            AMBER = 0xFFF59E0B, AMBER_TXT = 0xFFFCD34D, AMBER_BG = 0xFF3A260B, CHIP = 0xFF233044,
            CHIP_TXT = 0xFFCBD5E1, DANGER = 0xFFFCA5A5, DANGER_BG = 0xFF3F161B, INK = 0xFF0B0F17;

    /** Before the ids of the pack's rows. */
    private static final String PACK = "pack.";
    /** The same for the title's own choices, and for the events of its rumble. */
    private static final String OWN = "game.", EVENT = "rumble.";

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
        if (prefs.getBoolean("mute", false)) prefs.edit().putInt("volume", 0).apply(); // the old Mute row
        prefs.edit().remove("mute").apply();
        applyVolume();
        engine.post(SHOW_FPS, prefs.getBoolean("fps", false) ? 1 : 0, null);
        engine.post(SCREEN, SHAPE_VALUES[shape()], null);
        if (shader() != 0) applyShader(shader());
        pack = MenuPack.read(host.pack(), host.titlePacks());
        changed = pack == null ? null : pack.settings.get(0);
        if (pack == null && tab == ENHANCEMENTS) tab = DISPLAY;
        applyPack();
        applyTiming();
        applyMusic();
        for (Option o : host.gameOptions()) host.gameOption(o.key, chosen(o));
        applyRumble();
        if (host.hasFastTransitions()) engine.post(FAST_TRANSITIONS, fastTransitions() ? 1 : 0, null);
        host.cornerMapChanged();
    }

    /** The touch buttons' tick, 0 (off) to 3; older versions had a switch. */
    public static int touchTick(SharedPreferences controls) {
        return Math.max(0, Math.min(3, controls.getInt("tick", controls.getBoolean("haptics", true) ? 1 : 0)));
    }

    /** 0 = no corner map, else its size, 1 to 3. */
    public int cornerMap() { return host.hasCornerMap() ? Math.max(0, Math.min(3, prefs.getInt("cornermap", 2))) : 0; }

    /** Width by height of the picture as it is shown; 0 = it fills the screen. */
    public float pictureAspect() {
        switch (shape()) {
            case 0: return 4f / 3f;
            case 1: return 8f / 7f;
            case WIDE: return 16f / 9f;
            default: return 0;
        }
    }

    private boolean fastTransitions() { return prefs.getBoolean("fasttransitions", true); }

    private int chosen(Option o) { return Math.max(0, Math.min(o.choices.length - 1, prefs.getInt(OWN + o.key, o.first))); }

    private int rumbleLevel() { return Math.max(0, Math.min(3, controls.getInt("rumble", 2))); }
    private int rumbleMask() { return controls.getInt("rumbleevents", 0xFF); }
    private void applyRumble() { if (host.rumbleEvents().length > 0) host.rumble(rumbleLevel(), rumbleMask()); }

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

    private static final int STRETCHED = 2, WIDE = 3, FULL = 4;

    private boolean offers(int shape) {
        return shape == STRETCHED ? host.hasStretched() : shape == WIDE ? host.hasWidescreen()
                : shape != FULL || host.hasWidescreen() && host.hasFullScreen();
    }

    private int nextShape(int dir) {
        int s = shape();
        do s = (s + dir + SHAPES.length) % SHAPES.length; while (!offers(s));
        return s;
    }

    private int shape() {
        int s = prefs.getInt("shape", 0);
        if (s == STRETCHED && !offers(s) && offers(FULL)) s = FULL;   // what fills the screen now
        return s >= 0 && s < SHAPES.length && offers(s) ? s : 0;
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

    // ---- the pack's settings ----

    private MenuPack pack;
    private boolean packOn;                    // the engine has one of its looks
    private Option changedOption;              // the same on the Game tab
    private MenuPack.Setting changed;          // whose choice the bottom line explains

    private MenuPack.Choice chosen(MenuPack.Setting s) { return s.choices.get(s.find(prefs.getInt(s.key, 0))); }

    private void applyPack() {
        int value = 0;
        if (pack != null) for (MenuPack.Setting s : pack.settings) {
            if (s.own) host.packSetting(s.key, chosen(s).value);
            else value |= chosen(s).value;
        }
        if (value == 0 && !packOn) return;
        packOn = value != 0;
        engine.await(engine.post(MODE7, value, packOn ? host.pack().getPath() : null), ok -> {
            if (ok || !packOn) return;
            engine.say("The pack's looks don't run on this phone");
            SharedPreferences.Editor e = prefs.edit();
            for (MenuPack.Setting s : pack.settings) if (!s.own) e.remove(s.key);
            e.apply();
            applyPack();
            invalidate();
        });
    }

    /** The line at the bottom: what the choice last changed does. */
    private String help() {
        if (tab == GAME && changedOption != null && changedOption.help != null)
            return changedOption.name + ": " + changedOption.help;
        if (tab != ENHANCEMENTS || pack == null) return null;
        MenuPack.Choice c = chosen(changed);
        return changed.name + " \u2013 " + c.name + ": " + c.help;
    }

    private void applyVolume() {
        engine.post(VOLUME, prefs.getInt("volume", 100), null);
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

    /** Enhancements is only there with a pack, Game with choices of the title, Time with a clock in the cartridge. */
    private int[] tabs() {
        boolean[] there = { true, pack != null, true, true, true, true, host.hasClock(), !host.gameOptions().isEmpty() };
        int[] order = { DISPLAY, ENHANCEMENTS, GAME, CONTROLS, AUDIO, SAVES, TIME, SYSTEM }, tabs = new int[order.length];
        int n = 0;
        for (int t : order) if (there[t]) tabs[n++] = t;
        return Arrays.copyOf(tabs, n);
    }

    private List<Row> rows() {
        List<Row> r = new ArrayList<>();
        switch (tab) {
            case DISPLAY:
                r.add(pick("shape", "Aspect ratio", SHAPES[shape()]));
                r.add(pick("shader", "Shader", SHADERS[shader()]));
                if (host.hasCornerMap()) r.add(pick("cornermap", "Mini map", MAPS[cornerMap()]));
                break;
            case GAME:
                for (Option o : host.gameOptions()) r.add(pick(OWN + o.key, o.name, o.choices[chosen(o)]));
                break;
            case ENHANCEMENTS:
                if (pack != null)
                    for (MenuPack.Setting s : pack.settings) r.add(pick(PACK + s.key, s.name, chosen(s).name));
                break;
            case CONTROLS:
                r.add(pick("visible", "Touch controls", !controls.contains("visible") ? "Auto"
                        : onOff(controls.getBoolean("visible", true))));
                r.add(pick("size", "Button size", controls.getInt("size", 100) + "%"));
                r.add(pick("opacity", "Button opacity", controls.getInt("opacity", 60) + "%"));
                if (host.hasAreaMap()) r.add(pick("map", "Map button", onOff(controls.getBoolean("map", false))));
                r.add(pick("tick", "Vibrate on press", TICKS[touchTick(controls)]));
                r.add(act("resetpad", "Reset touch controls", "", true));
                if (host.rumbleEvents().length > 0) r.add(pick("rumble", "Rumble", RUMBLES[rumbleLevel()]));
                if (host.rumbleEvents().length > 1 && rumbleLevel() > 0)
                    for (int i = 0; i < host.rumbleEvents().length; i++)
                        r.add(pick(EVENT + i, "Rumble: " + host.rumbleEvents()[i], onOff((rumbleMask() >> i & 1) != 0)));
                break;
            case AUDIO:
                r.add(pick("volume", "Volume", prefs.getInt("volume", 100) + "%"));
                if (host.hasMusicPack()) r.add(pick("music", "Music", recordings() ? "MSU-1" : "Original"));
                break;
            case SAVES: {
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
                r.add(pick("speed", "Game speed", speed == 1 ? "Normal" : speed + "x"));
                r.add(pick("fps", "Show FPS", onOff(prefs.getBoolean("fps", false))));
                if (host.hasFastTransitions()) r.add(pick("fasttransitions", "Fast transitions", onOff(fastTransitions())));
                if (host.hasSoundTiming()) r.add(pick("timing", "Sound timing test", onOff(timing())));
                if (host.hasReports()) r.add(pick("report", "Report button", onOff(controls.getBoolean("report", true))));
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
        if (row.id.startsWith(PACK)) {
            for (MenuPack.Setting s : pack.settings) {
                if (!row.id.equals(PACK + s.key)) continue;
                int n = s.choices.size();
                e.putInt(s.key, s.choices.get((s.find(chosen(s).id) + dir + n) % n).id).apply();
                changed = s;
            }
            applyPack();
            invalidate();
            return;
        }
        if (row.id.startsWith(OWN)) {
            for (Option o : host.gameOptions()) {
                if (!row.id.equals(OWN + o.key)) continue;
                int now = (chosen(o) + dir + o.choices.length) % o.choices.length;
                e.putInt(OWN + o.key, now).apply();
                changedOption = o;
                host.gameOption(o.key, now);
            }
            invalidate();
            return;
        }
        if (row.id.startsWith(EVENT)) {
            c.putInt("rumbleevents", rumbleMask() ^ 1 << Integer.parseInt(row.id.substring(EVENT.length()))).apply();
            applyRumble();
            invalidate();
            return;
        }
        switch (row.id) {
            case "rumble":
                c.putInt("rumble", (rumbleLevel() + dir + RUMBLES.length) % RUMBLES.length).apply();
                applyRumble();
                host.rumblePreview();
                break;
            case "cornermap":
                e.putInt("cornermap", (cornerMap() + dir + MAPS.length) % MAPS.length).apply();
                host.cornerMapChanged();
                break;
            case "fasttransitions":
                e.putBoolean("fasttransitions", !fastTransitions()).apply();
                engine.post(FAST_TRANSITIONS, fastTransitions() ? 1 : 0, null);
                break;
            case "shape": {
                int s = nextShape(dir);
                e.putInt("shape", s).apply();
                engine.post(SCREEN, SHAPE_VALUES[s], null);
                host.cornerMapChanged();
                break;
            }
            case "shader": {
                int f = (shader() + dir + SHADERS.length) % SHADERS.length;
                e.putString("shader", SHADER_FILES[f]).apply();
                applyShader(f);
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
            case "map":
                c.putBoolean("map", !controls.getBoolean("map", false)).apply();
                host.controlsChanged();
                break;
            case "report":
                c.putBoolean("report", !controls.getBoolean("report", true)).apply();
                host.controlsChanged();
                break;
            case "tick":
                c.putInt("tick", (touchTick(controls) + dir + TICKS.length) % TICKS.length).apply();
                host.controlsChanged();
                break;
            case "resetpad":
                c.remove("visible").remove("size").remove("opacity").remove("haptics").remove("tick").apply();
                host.resetPlaces();
                host.controlsChanged();
                engine.say("Touch controls reset");
                break;
            case "volume":
                e.putInt("volume", step(VOLUMES, prefs.getInt("volume", 100), dir, true)).apply();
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
    private float rowHeight() { return (bodyBottom() - bodyTop()) / ROWS; }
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
    private float rowText() { return Math.min(rowHeight() * 0.38f, panel.width() * 0.034f); }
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
            int[] tabs = tabs();
            tab = tabs[Math.min(tabs.length - 1, (int) ((y - bodyTop()) / tabHeight()))];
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
        String longest = pack == null ? "Controls" : "Enhancements";
        for (int i = 0; i < tabs.length; i++) {
            RectF t = new RectF(panel.left + pad * 0.8f, top + i * th + th * 0.05f, railR - pad * 0.3f, top + (i + 1) * th - th * 0.05f);
            boolean on = tabs[i] == tab;
            if (on) box(c, t, rad * 0.5f, CARD_SEL, AMBER, 1.5f * d);
            float icon = Math.min(th * 0.42f, t.width() * 0.2f), ix = t.left + pad * 0.6f + icon / 2;
            drawIcon(c, tabs[i], ix, t.centerY(), icon, on ? AMBER_TXT : SUB);
            float lx = ix + icon / 2 + pad * 0.5f;
            write(c, TABS[tabs[i]], lx, t.centerY(), fit(longest, th * 0.36f, t.right - lx - pad * 0.3f), 0, on ? TEXT : SUB);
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
            case DISPLAY: // monitor
                c.drawRect(x - u, y - u * 0.8f, x + u, y + u * 0.55f, stroke);
                c.drawLine(x, y + u * 0.55f, x, y + u, stroke);
                c.drawLine(x - u * 0.55f, y + u, x + u * 0.55f, y + u, stroke);
                break;
            case ENHANCEMENTS: // two sparkles
                for (int i = 0; i < 2; i++) {
                    float r = i == 0 ? u * 0.85f : u * 0.38f, w = r * 0.24f, sx = i == 0 ? x - u * 0.15f : x + u * 0.68f, sy = i == 0 ? y + u * 0.12f : y - u * 0.62f;
                    p.moveTo(sx, sy - r); p.lineTo(sx + w, sy - w);
                    p.lineTo(sx + r, sy); p.lineTo(sx + w, sy + w);
                    p.lineTo(sx, sy + r); p.lineTo(sx - w, sy + w);
                    p.lineTo(sx - r, sy); p.lineTo(sx - w, sy - w);
                    p.close();
                }
                c.drawPath(p, fill);
                break;
            case CONTROLS: // gamepad
                c.drawRoundRect(new RectF(x - u, y - u * 0.62f, x + u, y + u * 0.62f), u * 0.6f, u * 0.6f, stroke);
                c.drawLine(x - u * 0.7f, y, x - u * 0.26f, y, stroke);
                c.drawLine(x - u * 0.48f, y - u * 0.22f, x - u * 0.48f, y + u * 0.22f, stroke);
                c.drawCircle(x + u * 0.38f, y + u * 0.14f, u * 0.12f, fill);
                c.drawCircle(x + u * 0.64f, y - u * 0.16f, u * 0.12f, fill);
                break;
            case AUDIO: // speaker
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
            case SAVES: // floppy
                c.drawRect(x - u, y - u, x + u, y + u, stroke);
                c.drawRect(x - u * 0.45f, y - u, x + u * 0.45f, y - u * 0.25f, stroke);
                c.drawRect(x - u * 0.55f, y + u * 0.15f, x + u * 0.55f, y + u, stroke);
                break;
            case GAME: // three sliders
                for (int i = -1; i <= 1; i++) {
                    float ly = y + i * u * 0.65f;
                    c.drawLine(x - u, ly, x + u, ly, stroke);
                    c.drawCircle(x + (i == 0 ? -0.4f : 0.4f) * u, ly, u * 0.2f, fill);
                }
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
