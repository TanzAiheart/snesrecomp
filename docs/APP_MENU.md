# The app menu

One in-game menu for every port: a drawer with tabs, after the Metal Max Returns
app. The game is paused while it is open and is still drawn behind it. It
replaces the fork's settings menu, save-state browser and rewind, which are only
built with `-DSNESRECOMP_OLD_MENUS=ON`; their files stay, so that updates of the
fork merge.

| Part | File |
|---|---|
| Menu | `android/java/io/snesrecomp/menu/GameMenu.java` |
| JNI | `runner/src/desktop/android_menu.c` |
| Requests, run on the emulation thread | `runner/src/desktop/android_host.h`, `RunAndroidRequest` in `host_main.c` |
| Shaders | `runner/assets/shaders` |

`tools/build_android.py` compiles the menu into the title's app and packs the
shaders into `content.zip` as `assets/shaders/`; the title unpacks that file into
its data folder.

## Using it in a title

In the activity that hosts the game, once SDL's layout exists:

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

A port with a map of its own returns true from `hasAreaMap()`. The tab then has **Map
button** (`overlay` preference `map`), off until the player turns it on. The title draws the
button and decides what it does. **Report button** (`report`, on) works the same way for a
port that returns true from `hasReports()`.

A port with its own wide picture (`SnesDesktopHostGame.native_widescreen`) returns
true from `hasWidescreen()`. The menu then offers **16:9 (widescreen)**, which sets
`g_config.widescreen`; the port's `prepare_frame` picks the frame's width from it. Set
`widescreen_off_by_default` too, or a new `config.ini` starts wide.

A port can let the player add a pack with looks for its Mode 7 scenes, and returns that file
from `pack()`. The Display tab then has the settings that are in the pack, and explains the
one changed last at the bottom. The app itself has none of their names or choices
(`docs/GPU_HD_MODE7.md`).

A port that plays an MSU-1 music pack returns true from `hasMusicPack()` once one is
installed. The Audio tab then offers **Music: MSU-1 / Original**, which calls
`SnesDesktopHostGame.choose_music`.

Set `RtlGameInfo.battery_has_save` if loading a save state must not replace the
in-game saves.

There is no menu on a PC yet. The save-state, speed and volume hotkeys work there.

## Testing

A PC build with `SNES_HOST_ANDROID_REQUESTS=1` and `android_host.c` runs the same
requests. `GameMenu.Engine` can be replaced to test the menu without a game.
