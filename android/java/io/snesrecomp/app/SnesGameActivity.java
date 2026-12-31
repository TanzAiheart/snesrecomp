package io.snesrecomp.app;

import android.content.Context;
import android.content.SharedPreferences;
import android.content.pm.ActivityInfo;
import android.content.pm.PackageManager;
import android.hardware.input.InputManager;
import android.os.Build;
import android.os.Bundle;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.Window;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;

import io.snesrecomp.menu.GameMenu;

import org.libsdl.app.SDLActivity;

/**
 * The screen every port plays on. SDL hosts the game (libmain.so's SDL_main is
 * the framework's desktop host). This adds the touch controls and the in-game
 * menu, and maps the activity lifecycle onto the host's pause/quit requests.
 *
 * A port without extras uses it as it is. One with extras extends it: the has…()
 * methods of GameMenu.Host turn on rows of the menu, and the protected methods
 * here take what the port adds. docs/ANDROID_APP.md.
 */
public class SnesGameActivity extends SDLActivity implements InputManager.InputDeviceListener, GameMenu.Host {
    /* runner/src/desktop/android_app.c */
    private static native void nativeInput(int buttons);
    private static native void nativePauseGame(boolean paused);
    private static native void nativeQuitGame();
    private static native void nativeRumble(int level, int events);
    private static native void nativeRumblePreview();
    private static native String nativeRumbleRecent();
    private static native int nativeAreaMap(int[] info, int[] pixels, int[] markers, int known);

    protected TouchPad pad;     // null until the game's own screen exists
    protected GameMenu menu;
    private InputManager inputManager;
    private boolean nativeReady;
    private AreaMap areaMap;    // only with hasCornerMap()
    private AreaMap.Corner cornerMap;
    private AreaMap.Full fullMap;

    // ---- For the port ----

    /** Its own touch controls, when it has something else to touch. */
    protected TouchPad newPad() { return new TouchPad(this, this::sendButtons); }
    /** Add views the touch controls draw over, with addFull(). */
    protected void belowPad() { }
    /** Add views over the touch controls and under the menu; the native library is loaded. */
    protected void abovePad() { }
    /** Does the game itself go four ways right now, not eight? Asked ten times a second. */
    protected boolean fourWay() { return false; }
    /** May the map button be there right now? Asked ten times a second. */
    protected boolean mapAllowed() { return true; }
    /** A page of the port's own is open and keeps the game paused. */
    protected boolean pageOpen() { return fullMap != null; }
    /** Back, while pageOpen(). */
    protected void closePage() { closeMap(); }

    protected final void addFull(View v) {
        mLayout.addView(v, new ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
    }
    protected final SharedPreferences controls() { return getSharedPreferences("overlay", MODE_PRIVATE); }
    protected final void pauseGame(boolean paused) {
        if (paused) Haptics.stopRumble();
        if (!nativeReady) return;
        try { nativePauseGame(paused); } catch (UnsatisfiedLinkError ignored) { }
    }
    protected final void sendButtons(int mask) {
        if (!nativeReady) return;
        try { nativeInput(mask); } catch (UnsatisfiedLinkError ignored) { }
    }

    // ---- Start ----

    @Override
    protected String[] getLibraries() { return new String[] { "SDL3", "main" }; }

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        hideSystemBars();
        keepSystemBarsHidden();
        nativeReady = !mBrokenLibraries;
        Haptics.init(this);
        if (mLayout == null || !nativeReady) return;
        belowPad();
        pad = newPad();
        addFull(pad);
        inputManager = (InputManager) getSystemService(Context.INPUT_SERVICE);
        inputManager.registerInputDeviceListener(this, null);
        pad.setOnMenu(this::openMenu);
        pad.setFourWaySource(this::fourWay);
        pad.setMapSource(this::mapAllowed);
        if (hasCornerMap()) {
            areaMap = new AreaMap();
            cornerMap = new AreaMap.Corner(this, areaMap, this::openMap);
            cornerMap.controlsEnd = pad::shoulderEnd;
            addFull(cornerMap);
            cornerMap.post(mapPoll);
        }
        abovePad();
        controlsChanged();
        menu = new GameMenu(this, this);
        menu.setVisibility(View.GONE);
        addFull(menu);
        menu.applyAll();
        updateGamepadState();
    }

    /** Full screen while playing: hide the status and navigation bars (a swipe
     *  from the edge shows them for a moment) and draw into the camera cutout. */
    private void hideSystemBars() {
        Window w = getWindow();
        if (Build.VERSION.SDK_INT >= 28) {
            WindowManager.LayoutParams lp = w.getAttributes();
            lp.layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
            w.setAttributes(lp);
        }
        if (Build.VERSION.SDK_INT >= 30) {
            w.setDecorFitsSystemWindows(false);
            WindowInsetsController c = w.getInsetsController();
            if (c != null) {
                c.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
                c.hide(WindowInsets.Type.systemBars());
            }
        } else {
            w.getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_FULLSCREEN
                    | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
                    | View.SYSTEM_UI_FLAG_LAYOUT_STABLE | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
                    | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN);
        }
    }

    /** SDL or a touch can bring the bars back for good, over A and Start.
     *  Hide them again shortly after. Bars from an edge swipe are not reported
     *  here and leave by themselves. */
    private void keepSystemBarsHidden() {
        View decor = getWindow().getDecorView();
        Runnable hide = this::hideSystemBars;
        if (Build.VERSION.SDK_INT >= 30) {
            decor.setOnApplyWindowInsetsListener((v, insets) -> {
                decor.removeCallbacks(hide);
                if (insets.isVisible(WindowInsets.Type.navigationBars())
                        || insets.isVisible(WindowInsets.Type.statusBars())) decor.postDelayed(hide, 1500);
                return v.onApplyWindowInsets(insets);
            });
        } else {
            decor.setOnSystemUiVisibilityChangeListener(vis -> {
                decor.removeCallbacks(hide);
                if ((vis & View.SYSTEM_UI_FLAG_HIDE_NAVIGATION) == 0) decor.postDelayed(hide, 1500);
            });
        }
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) hideSystemBars();
    }

    /** SDL frees the rotation once its resizable window opens; keep the
     *  manifest's landscape, either way up. */
    @Override
    public void setOrientationBis(int w, int h, boolean resizable, String hint) {
        setRequestedOrientation(ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE);
    }

    // ---- In-game menu ----

    protected final boolean menuOpen() { return menu != null && menu.getVisibility() == View.VISIBLE; }

    protected final void openMenu() {
        if (menu == null || menuOpen() || pageOpen()) return;
        pad.letGo();
        pauseGame(true);
        menu.opened();
        menu.setVisibility(View.VISIBLE);
    }

    @Override
    public void resumeGame() {
        if (!menuOpen()) return;
        menu.setVisibility(View.GONE);
        pauseGame(false);
    }

    @Override
    public void quitGame() { nativeQuitGame(); }

    /** The app's name and version, for the menu's first line. */
    @Override
    public String title() { return getApplicationInfo().loadLabel(getPackageManager()).toString(); }
    @Override
    public String version() {
        try {
            return getPackageManager().getPackageInfo(getPackageName(), 0).versionName;
        } catch (PackageManager.NameNotFoundException e) { return ""; }
    }

    /** The touch controls' settings, from the menu's Controls tab. A port with a map or
     *  report button calls this first, then sets its own. */
    @Override
    public void controlsChanged() {
        SharedPreferences prefs = controls();
        pad.setUserChoice(prefs.contains("visible") ? prefs.getBoolean("visible", true) : null);
        pad.setStyle(prefs.getInt("size", 100) / 100f, prefs.getInt("opacity", 60) / 100f,
                GameMenu.touchTick(prefs));
    }

    // ---- Rumble (docs/RUMBLE.md) ----

    /** From the emulation thread, by way of android_app.c. */
    @SuppressWarnings("unused")
    public static void onNativeRumble(int low, int high, int ms) { Haptics.rumble(low, high, ms); }

    @Override
    public void rumble(int level, int events) {
        if (nativeReady) nativeRumble(level, events);
        if (level == 0) Haptics.stopRumble();
    }
    @Override
    public void rumblePreview() { if (nativeReady) nativeRumblePreview(); }
    /** The last effects the game asked for, and what the table said: for a page or a log. */
    protected final String recentRumble() { return nativeReady ? nativeRumbleRecent() : ""; }

    // ---- The corner map (area_map.h) ----

    private static final int MAP_POLL_MS = 100;
    private final Runnable mapPoll = new Runnable() {
        @Override public void run() {
            if (areaMap == null) return;
            if (areaMap.update((info, pixels, markers, known) -> nativeAreaMap(info, pixels, markers, known))) {
                cornerMap.invalidate();
                if (fullMap != null) fullMap.invalidate();
            }
            cornerMap.postDelayed(this, MAP_POLL_MS);
        }
    };

    @Override
    public void cornerMapChanged() {
        if (cornerMap == null || menu == null) return;
        float shape = menu.pictureAspect();
        cornerMap.pictureAspect = shape > 0 ? shape : 100;   // the box starts at the screen's own edge
        cornerMap.setStyle(menu.cornerMap() > 0, menu.cornerMap() - 1);
    }

    private void openMap() {
        if (fullMap != null || menuOpen()) return;
        pad.letGo();
        pauseGame(true);
        fullMap = new AreaMap.Full(this, areaMap, this::closeMap);
        addFull(fullMap);
    }

    private void closeMap() {
        if (fullMap == null) return;
        mLayout.removeView(fullMap);
        fullMap = null;
        pauseGame(false);
    }

    private void updateGamepadState() {
        Haptics.refreshGamepad();
        if (pad == null) return;
        boolean found = false;
        for (int id : InputDevice.getDeviceIds()) {
            InputDevice d = InputDevice.getDevice(id);
            if (d == null || d.isVirtual()) continue;
            int s = d.getSources();
            if ((s & InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD
                    || (s & InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK) {
                found = true;
                break;
            }
        }
        pad.setGamepadPresent(found);
    }

    @Override public void onInputDeviceAdded(int id) { updateGamepadState(); }
    @Override public void onInputDeviceRemoved(int id) { updateGamepadState(); }
    @Override public void onInputDeviceChanged(int id) { updateGamepadState(); }

    // ---- Lifecycle and keys ----

    @Override
    protected void onPause() {
        if (pad != null) pad.letGo();
        pauseGame(true);
        super.onPause();
    }

    @Override
    protected void onResume() {
        hideSystemBars();
        super.onResume();
        if (!menuOpen() && !pageOpen()) pauseGame(false); // an open menu or page keeps the game paused
        updateGamepadState();
    }

    @Override
    protected void onDestroy() {
        if (inputManager != null) inputManager.unregisterInputDeviceListener(this);
        super.onDestroy();
    }

    /** Back (the system gesture or a phone's back key) opens and closes the
     *  menu; controller buttons are left to SDL. */
    @Override
    public boolean dispatchKeyEvent(KeyEvent event) {
        if (event.getKeyCode() == KeyEvent.KEYCODE_BACK && !isGamepadEvent(event)) {
            if (event.getAction() == KeyEvent.ACTION_UP) onBackPressed();
            return true;
        }
        return super.dispatchKeyEvent(event);
    }

    @Override
    public void onBackPressed() {
        if (menu == null) finish();
        else if (pageOpen()) closePage();
        else if (menuOpen()) resumeGame();
        else openMenu();
    }

    private static boolean isGamepadEvent(KeyEvent e) {
        int s = e.getSource();
        return (s & InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD
                || (s & InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK;
    }
}
