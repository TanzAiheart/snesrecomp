# The Android app

Every port has the same app: a first screen, a game screen with touch controls,
and the in-game menu. All of it is in the framework. A project only has what is
its own.

## Add it to a game

From the game's repository, once it builds on a PC:

```sh
python3 snesrecomp/tools/new_android/add_android.py
git add -A
ANDROID_HOME=<sdk> scripts/build_apk.sh <rom> <work-dir>
```

The first line writes `android/`, `scripts/build_apk.sh`, the android part of
`title.json` and the `if(ANDROID)` branch of `CMakeLists.txt`. It reads the name
and the ROM's digest from `rom_identity.txt`. Files that exist are kept, so it can
be run again. `--id` sets another application id; choose it before the first
install, because it can never change after that.

It also makes a signing key for the project, `android/signing/app.keystore`. Keep
it, and keep it out of public repositories (`android/signing/README.md` in the
project).

The build needs Java 17+ and the Android SDK: platform 35, build-tools 35.0.0, NDK
27.2.12479018, cmake 3.31.6. Only files git knows are built. The version is the
project's `VERSION`; raise `versionCode` in `android/app/build.gradle` for every APK.

## What it does without a line of code

| Part | File in `android/java/io/snesrecomp` |
|---|---|
| First screen: choose and check the ROM, Play, import and export the save, save the log | `app/SnesLauncherActivity.java` |
| Its look | `menu/LauncherPage.java` |
| Game screen: full screen, pause when it leaves the front, Back opens the menu | `app/SnesGameActivity.java` |
| Touch controls: joystick, face buttons, L and R, small Select and Start in the middle; hidden while a controller is connected | `app/TouchPad.java` |
| In-game menu ([APP_MENU.md](APP_MENU.md)) | `menu/GameMenu.java` |

The native side is `runner/src/desktop/android_*.c`. Sound, shaders and the picture
are the framework's as well.

## What a game adds

Its `LauncherActivity` and `GameActivity` start out empty. Override what the game
needs; leave the look alone.

**`LauncherActivity`**

| Method | For |
|---|---|
| `addSections()`, `addGameRows(section)` | rows for packs, a language, … |
| `refreshRows()` | what those rows say; called whenever something changed |
| `open()`, `create()`, `ask()` with a request from `FIRST_REQUEST` up, then `picked()` | letting the player choose a file |
| `saveProblem(sram)`, `describeSave(file)` | checking and describing this game's battery saves |
| `saveSize()` | when the ROM's header is wrong about it |
| `addSaveRows()`, `addHelpRows()`, `about()`, `notice()`, `accent()` | more rows, texts and the colour |

Call `stopGame()` before changing a file the game has open.

**`GameActivity`**

| Method | For |
|---|---|
| the `has…()` methods of `GameMenu.Host` | rows of the menu, such as 16:9 ([APP_MENU.md](APP_MENU.md)) |
| `rumbleEvents()` | rumble from the game's sound effects ([RUMBLE.md](RUMBLE.md)) |
| `gameOptions()`, `gameOption()` | the title's own choices, on the Game tab |
| `hasCornerMap()` | the map in the corner, below |
| `fourWay()` | true where the game itself only goes four ways: the joystick becomes a circle cut in four |
| `belowPad()`, `abovePad()` | views of the game's own, such as a map |
| `pageOpen()`, `closePage()` | a page that keeps the game paused |
| `newPad()` | a `TouchPad` of its own, for something else to touch |
| `mapAllowed()` | false while the map button should not be there: someone speaks, a scene plays |
| `controlsChanged()` | call `super` first, then `pad.setOnMap()` or `pad.setOnReport()` for those buttons |

**The corner map.** The title gives a picture of the area, one pixel per tile, the player's place and up to 128
markers (entrances, chests, hidden things) with `SnesAreaMapSetSource` (`runner/src/desktop/area_map.h`), and
returns true from `hasCornerMap()`. The framework draws it in the corner of the picture and opens the full map
on a tap. Read the map from the game's own data in RAM, average each tile's colours, and clear
`kSnesAreaMap_Visible` in battles, menus and fades. A port that draws its own map uses `hasAreaMap()` instead.
A port that overrides `pageOpen()` or `closePage()` calls `super` for this one.

Changed art, its names and its settings belong in a pack the player adds, not in the
APK: without the pack, nothing of it shows ([GPU_HD_MODE7.md](GPU_HD_MODE7.md),
[SPRITE_ART.md](SPRITE_ART.md)).

## A port that already has an app

Move it over one class at a time: extend `SnesLauncherActivity` and
`SnesGameActivity`, delete what they already do, and drop `nativeInput`,
`nativePauseGame` and `nativeQuitGame` from the port's JNI file. Keep the application
id, the signing key and the names of the files in the data folder, or the player
loses their saves. `TanzAiheart/Terranigma` is an example with maps, packs and a log.
