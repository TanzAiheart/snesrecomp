# The app menu (Android)

One in-game menu for the Android ports: a drawer with tabs. The game is paused
while it is open and is still drawn behind it. This is the plain part of the
menu on the `Rage4CalmSnesRecomp` branch: screen shape, shaders, FPS, touch controls,
volume, 12 save-state slots and a quick one, reset and return to the launcher.
Game speed, packs, music and sound timing need that branch's
engine and are left out. The `Host` methods, preferences and command numbers here
are the same there, so a title can move to the full menu unchanged.

| Part | File |
|---|---|
| Menu | `android/java/io/snesrecomp/menu/GameMenu.java` |
| JNI | `runner/src/desktop/android_menu.c` |
| Requests, run on the emulation thread | `runner/src/desktop/android_host.h`, `RunAndroidRequest` in `host_main.c` |

## Using it in a title

Add `snesrecomp/android/java` to the app's `java.srcDirs`. In the activity that
hosts the game, once SDL's layout exists:

```java
menu = new GameMenu(this, this);   // the activity implements GameMenu.Host
menu.setVisibility(View.GONE);
mLayout.addView(menu, matchParent);
menu.applyAll();                   // sends the stored choices
```

To open it: let go of the touch buttons, pause the game, `menu.opened()`, make it
visible. `resumeGame()` is the reverse. Keep the game paused when the app comes
back with the menu open.

The Controls tab writes the `overlay` preferences: `visible` (absent = automatic),
`size` and `opacity` in percent, `haptics`. The title applies them in
`controlsChanged()`. Everything else is in the `menu` preferences.

The Shader row lists the presets it finds in the app's data folder, under
`assets/shaders/`, and is absent without any: [ANDROID_SHADERS.md](ANDROID_SHADERS.md).

Set `RtlGameInfo.battery_has_save` if loading a save state from this menu must not
replace the in-game saves. It is only right for a game that touches its battery
RAM to save and load, and for nothing else.

A title whose cartridge has a clock returns true from `hasClock()` and gets a Time
tab: the game's date, a skip by an amount, a jump to an hour, Sunday or one of the
title's own `clockDays()`, and back to real time. A skip moves the cartridge clock
(`RtlCartClockSkip`), as if the console had been off that long. On a PC
`cart_clock_skip` in the host descriptor binds Ctrl+T (an hour), Alt+T (a day) and Shift+T (back to real time), and
an input script has `clock <seconds>`.

The host keeps such a clock at real time (`RtlCartClockUpdate`): time spent paused, in
slow frames or lost to a save state is added, and a loaded state never puts it back.
Scripts, captures, replays, netplay and `SNESRECOMP_RTC_EPOCH` leave it on emulated
time, so those runs repeat; `SNESRECOMP_RTC_FOLLOW=0` or `1` overrides that.

A PC build keeps the save-state browser, rewind and hotkeys it has.
