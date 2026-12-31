# The app menu

One in-game menu for every port: a drawer with tabs, after the Metal Max Returns
app. The game is paused while it is open and is still drawn behind it. It
replaces the fork's settings menu, save-state browser and rewind, which are only
built with `-DSNESRECOMP_OLD_MENUS=ON`; their files stay, so that updates of the
fork merge.

A new port gets the menu, the first screen and the touch controls together, ready made:
[ANDROID_APP.md](ANDROID_APP.md).

| Part | File |
|---|---|
| Menu | `android/java/io/snesrecomp/menu/GameMenu.java` |
| First screen (launcher) | `android/java/io/snesrecomp/menu/LauncherPage.java` |
| JNI | `runner/src/desktop/android_menu.c` |
| Requests, run on the emulation thread | `runner/src/desktop/android_host.h`, `RunAndroidRequest` in `host_main.c` |
| Shaders | `runner/assets/shaders` |

`tools/build_android.py` compiles the menu into the title's app and packs the
shaders into `content.zip` as `assets/shaders/`; the title unpacks that file into
its data folder.

## What a new game gets

A title that only implements the required `Host` methods has this menu. It is the default for every
new port; don't trim or restyle it per game.

| Tab | Rows, with their first value |
|---|---|
| Display | Aspect ratio: 4:3 (TV) · Shader: Off |
| Controls | Touch controls: Auto · Button size: 100% · Button opacity: 60% · Vibrate on press: Light · Reset touch controls |
| Audio | Volume: 100% |
| Saves | Quick save · Quick load · Slot: 1 · Save to slot · Load slot |
| System | Game speed: Normal · Show FPS: Off · Reset game · Return to launcher |

Aspect ratio offers 4:3 (TV), 8:7 (square pixels) and Stretched. Every extra is off until the title
says it has it:

| `Host` method | Adds |
|---|---|
| `hasWidescreen()`, `hasFullScreen()` | Display, Aspect ratio: 16:9 (widescreen), Full screen |
| `pack()`, `titlePacks()` | the Enhancements tab, with the pack's own settings |
| `hasAreaMap()` | Controls: Map button |
| `gameOptions()`, `gameOption()` | the Game tab, with the title's own choices (tweaks) |
| `rumbleEvents()` | Controls: Rumble, and a switch for each event ([RUMBLE.md](RUMBLE.md)) |
| `hasCornerMap()` | Display: Mini map (Off, Small, Medium, Large) |
| `hasFastTransitions()` | System: Fast transitions |
| `hasMusicPack()` | Audio: Music |
| `hasSoundTiming()`, `hasReports()` | System: Sound timing test, Report button |

The required methods are `title()`, `version()`, `controlsChanged()`, `resumeGame()` and `quitGame()`.
Add a row that any game could use here, behind a `has…()` that is false by default.

## Using it in a title

`SnesGameActivity` does all of this. A port with an activity of its own does it once SDL's layout exists:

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
`size` and `opacity` in percent, `tick` (0 to 3; `haptics` in older versions). The title applies them in
`controlsChanged()`. **Reset touch controls** removes these four and calls `resetPlaces()`, where
the title forgets buttons the player has moved. Everything else is in the `menu` preferences.

A choice of the title itself is a `GameMenu.Option`: a key, a name, a line of help, the place of the first
choice and the choices. `gameOption(key, choice)` gets each one at the start and after a change, on the UI
thread. The game is paused then, but the first call may come before it runs: keep the value, and apply
it in `on_machine_ready` too.

A port with a map of its own returns true from `hasAreaMap()`. The tab then has **Map
button** (`overlay` preference `map`), off until the player turns it on. The title draws the
button and decides what it does. **Report button** (`report`, on) works the same way for a
port that returns true from `hasReports()`; it is in the System tab, with the game speed, the FPS
counter and the sound timing test. There is no Mute: a stored one becomes volume 0.

A port with its own wide picture (`SnesDesktopHostGame.native_widescreen`) returns
true from `hasWidescreen()`. The menu then offers **16:9 (widescreen)** as an aspect ratio, which sets
`g_config.widescreen`; the port's `prepare_frame` picks the frame's width from it. Set
`widescreen_off_by_default` too, or a new `config.ini` starts wide. If it also returns true
from `hasFullScreen()`, there is **Full screen** as well, which sets
`g_config.widescreen_fill` too: `prepare_frame` then picks a width that fits the
drawable size it is given, and `compute_viewport` places it. A title that has no use for
**Stretched** then returns false from `hasStretched()`.

A port can let the player add a pack with looks for its Mode 7 scenes, and returns that file
from `pack()`. The menu then has an **Enhancements** tab with the settings that are in the pack, and explains the
one changed last at the bottom. The app itself has none of their names or choices
(`docs/GPU_HD_MODE7.md`).

A setting whose line starts with `own` instead of `setting` is for the port itself:
`packSetting(key, value)` gets the choice, at the start and after each change. Its values are
not part of the renderer's look. `own` settings stand first in the pack, where menus from
before them skip the choices, and last in the menu.

A port that plays an MSU-1 music pack returns true from `hasMusicPack()` once one is
installed. The Audio tab then offers **Music: MSU-1 / Original**, which calls
`SnesDesktopHostGame.choose_music`.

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

Set `RtlGameInfo.battery_has_save` if loading a save state must not replace the
in-game saves.

There is no menu on a PC yet. The save-state, speed and volume hotkeys work there.

## Testing

A PC build with `SNES_HOST_ANDROID_REQUESTS=1` and `android_host.c` runs the same
requests. `GameMenu.Engine` can be replaced to test the menu without a game.

## The first screen

`LauncherPage` is the first screen for every port: title, version, one big button, and cards with a
row for each thing the player can add or change. A row shows what is in use on the right. Held
sideways it has two columns, and it works with a controller. New ports use this page and don't draw
their own.

```java
page = new LauncherPage(this, "Title", BuildConfig.VERSION_NAME, accentColor);
LauncherPage.Section packs = page.section("Packs");
music = packs.row(LauncherPage.Icon.MUSIC, "Music", this::musicPack);
setContentView(page);

page.main("Play", true, this::startGame);              // "Choose ROM" while there is none
music.set("57 tracks", LauncherPage.Tone.GOOD);        // GOOD green with a tick, OLD red, ADD in the accent colour
page.say("");                                          // a line over the button: only when there is something to say
page.sheet("Save file", null).row(null, "Export save", "", this::exportSave).show();
```

The page knows no game. `SnesLauncherActivity` puts the ROM check, saves and logs on it; packs and texts are the title's. Its activity has to
handle `orientation|screenSize|smallestScreenSize|screenLayout` itself (`android:configChanges`), so
that turning the device doesn't restart an import. Keep actions that are used once in a sheet.
