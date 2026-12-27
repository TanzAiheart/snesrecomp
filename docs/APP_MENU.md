# The app menu

The in-game menu of the phone apps: a drawer with tabs, after the Metal Max Returns
app. The game is paused while it is open and is still drawn behind it. This is the
basic version of the menu on `Rage4CalmSnesRecomp`: save states, speed, volume,
touch controls, screen shape, shaders, FPS, reset and quit. That branch adds
Mode 7, packs and music. The command numbers are the same, so the two merge.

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
`controlsChanged()`. Everything else is in the `menu` preferences.

A port with its own wide picture (`SnesDesktopHostGame.native_widescreen`) returns
true from `hasWidescreen()`. The menu then offers **16:9 (widescreen)**, which sets
`g_config.widescreen`; the port's `prepare_frame` picks the frame's width from it. Set
`widescreen_off_by_default` too, or a new `config.ini` starts wide.

The Shader row lists the presets it finds in the app's data folder, under
`assets/shaders/`, and is absent without any: [ANDROID_SHADERS.md](ANDROID_SHADERS.md).

Set `RtlGameInfo.battery_has_save` if loading a save state must not replace the
in-game saves. It also covers the PC's slot hotkeys and save-state browser.

## Testing

`tests/host/android_requests_test.c` runs the queue. A PC build with
`SNES_HOST_ANDROID_REQUESTS=1` and `android_host.c` runs the same requests.
`GameMenu.Engine` can be replaced to test the menu without a game.
