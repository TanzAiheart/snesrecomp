# The app menu

The in-game menu of the phone apps: a drawer with tabs, after the Metal Max Returns
app. The game is paused while it is open and is still drawn behind it. This is the
basic version of the menu on `Rage4CalmSnesRecomp`: save states, speed, volume,
touch controls, aspect ratio, shaders, FPS, reset and quit. The Java is that branch's
(dd54fd2f) but for a longer wait at a slow start, and Aspect ratio, which is Screen shape there. What needs Mode 7, packs, music, a map,
reports or sound timing stays hidden, because the title does not say it has it, and the
engine here does not do it. The command numbers are the same, so the two merge.

| Part | File |
|---|---|
| Menu | `android/java/io/snesrecomp/menu/GameMenu.java` |
| JNI | `runner/src/desktop/android_menu.c` |
| Requests, run on the emulation thread | `runner/src/desktop/android_host.h`, `RunAndroidRequest` in `host_main.c` |

`tools/build_android.py` compiles the menu into the title's app. On a phone the
save-state browser (Select+R) and rewind do not open. A PC build is unchanged: it
has no app menu and keeps both.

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
`controlsChanged()`. **Reset touch controls** removes these four and calls `resetPlaces()`,
where a title forgets buttons the player has moved. There is no Mute: a stored one becomes
volume 0. Everything else is in the `menu` preferences.

A port with its own wide picture (`SnesDesktopHostGame.native_widescreen`) returns
true from `hasWidescreen()`. The menu then offers **16:9**, which sets
`g_config.widescreen`; the port's `prepare_frame` picks the frame's width from it. Set
`widescreen_off_by_default` too, or a new `config.ini` starts wide. If it also returns true
from `hasFullScreen()`, there is **Full screen** in place of Stretched, which sets
`g_config.widescreen_fill` too: `prepare_frame` then picks a width that fits the
drawable size it is given, and `compute_viewport` places it.

When the sound moves to another output (headphones, Bluetooth), the menu asks the engine
to open it again once the switch has settled, or Android can leave it with a long delay.

The Shader row needs the three presets in the app's data folder, under `assets/shaders/`: [ANDROID_SHADERS.md](ANDROID_SHADERS.md).

Set `RtlGameInfo.battery_has_save` if loading a save state must not replace the
in-game saves. It also covers the PC's slot hotkeys and save-state browser.

## Testing

`tests/host/android_requests_test.c` runs the queue. A PC build with
`SNES_HOST_ANDROID_REQUESTS=1` and `android_host.c` runs the same requests.
`GameMenu.Engine` can be replaced to test the menu without a game.
