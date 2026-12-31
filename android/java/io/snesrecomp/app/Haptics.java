package io.snesrecomp.app;

import android.content.Context;
import android.os.Build;
import android.os.VibrationEffect;
import android.os.Vibrator;
import android.os.VibratorManager;
import android.view.InputDevice;

/**
 * Vibration (docs/RUMBLE.md). The game's rumble goes to a connected controller that
 * has motors, else to the device's own. A touch button ticks on the device, whatever
 * the system's touch feedback is set to. The app needs the VIBRATE permission.
 */
final class Haptics {
    private static Vibrator device;
    private static Vibrator pad;
    private static final int[] TOUCH_MS = { 0, 12, 16, 22 };
    private static final int[] TOUCH_AMP = { 0, 70, 150, 255 };

    private Haptics() { }

    private static int clamp(int v) { return Math.max(0, Math.min(3, v)); }

    static void init(Context c) {
        if (Build.VERSION.SDK_INT >= 31) {
            VibratorManager vm = (VibratorManager) c.getSystemService(Context.VIBRATOR_MANAGER_SERVICE);
            device = vm != null ? vm.getDefaultVibrator() : null;
        } else {
            device = (Vibrator) c.getSystemService(Context.VIBRATOR_SERVICE);
        }
        refreshGamepad();
    }

    /** The first connected controller that has its own motors, if any. */
    static synchronized void refreshGamepad() {
        Vibrator found = null;
        for (int id : InputDevice.getDeviceIds()) {
            InputDevice d = InputDevice.getDevice(id);
            if (d == null || d.isVirtual()) continue;
            int s = d.getSources();
            boolean isPad = (s & InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD
                    || (s & InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK;
            if (!isPad) continue;
            Vibrator v = Build.VERSION.SDK_INT >= 31 ? d.getVibratorManager().getDefaultVibrator() : d.getVibrator();
            if (v != null && v.hasVibrator()) { found = v; break; }
        }
        if (pad != null && pad != found) stopRumble();
        pad = found;
    }

    /** Game rumble. low/high are 0..65535 motor strengths; ms 0 = stop. */
    static synchronized void rumble(int low, int high, int ms) {
        Vibrator v = pad != null ? pad : device;
        if (v == null || !v.hasVibrator()) return;
        int strength = Math.max(low, high);
        if (strength <= 0 || ms <= 0) { stopRumble(); return; }
        int amp = Math.max(1, Math.min(255, strength >> 8));
        oneShot(v, ms, amp);
    }

    static synchronized void stopRumble() {
        try {
            if (pad != null) pad.cancel();
            if (device != null) device.cancel();
        } catch (SecurityException ignored) { }
    }

    /** Touch tick on the device itself. */
    static boolean touch(int level) {
        if (level <= 0) return true;
        if (device == null || !device.hasVibrator()) return false;
        return oneShot(device, TOUCH_MS[clamp(level)], TOUCH_AMP[clamp(level)]);
    }

    /** False when the app has no VIBRATE permission. */
    private static boolean oneShot(Vibrator v, int ms, int amp) {
        try {
            v.vibrate(VibrationEffect.createOneShot(ms,
                    v.hasAmplitudeControl() ? amp : VibrationEffect.DEFAULT_AMPLITUDE));
            return true;
        } catch (SecurityException e) {
            return false;
        }
    }
}
