# From ROM to a finished app: the order that worked

[GETTING_STARTED.md](GETTING_STARTED.md) makes the project. This is what to do after it, learned on
Breath of Fire II. Each step has a check; don't go on before it passes.

## 1. Make it right

1. **Know the ROM.** Pin its SHA-256 in `rom_identity.txt`. Another revision or translation is
   another port with its own branch: share code between them, not addresses you have not checked.
2. **Find how the game waits.** Many RPGs run tasks that hand the CPU to each other. The routine that does
   the switch is an `hle_func` that calls `interp_bridge_lle_yield_unwind`
   ([LLE_SCHEDULER.md](LLE_SCHEDULER.md)). If it resumes at its own address, also exclude it from bouncing
   (`interp_bridge_set_lle_bounce_exclusions`), or it runs itself for ever: a freeze in the first seconds.
3. **Compare with the interpreter** over boot, menus, towns and battles ([ORACLE.md](ORACLE.md)).
4. **Get saves** from early to late in the game, load each one by script, and keep that set for every later
   change ([tools/playtest](../tools/playtest/README.md)).
5. **Grow the compiled part** with coverage from those runs ([COVERAGE_FEEDBACK.md](COVERAGE_FEEDBACK.md)). A
   public disassembly's routine addresses are good seeds: use the facts, credit it, and don't copy its text.
   Compare builds again after every regeneration.

## 2. Make the app

1. `tools/new_android/add_android.py` ([ANDROID_APP.md](ANDROID_APP.md)). Keep the signing key it makes, in a
   private place: without it the next version cannot be installed over the last one.
2. Raise `versionCode` for every APK, write what changed, and test on a real device. A PC build
   cannot show touch, vibration, the picture's shape or speed.

## 3. Make it better

Turn on one at a time, and compare with the stock picture and game after each.

| Feature | What the title gives | Guide |
|---|---|---|
| Fast transitions | `fast_transitions_default`, `hasFastTransitions()` | below |
| Rumble | a table of sound effects | [RUMBLE.md](RUMBLE.md) |
| Corner map | the area's map data | [ANDROID_APP.md](ANDROID_APP.md) |
| Tweaks (EXP, money, encounters, run) | hooks and `gameOptions()` | below |
| Wide picture | where the map is in RAM, when to stay 4:3 | [WIDESCREEN_PATTERNS.md](WIDESCREEN_PATTERNS.md) |
| Battle sides | made from the backdrop's own tiles | [tools/picture_sides](../tools/picture_sides/README.md) |
| New sprite art | a pack the player adds | [SPRITE_ART.md](SPRITE_ART.md) |

**Fast transitions.** Much of a black screen is the game sending music to the sound chip. The host runs
frames that are black *and* silent without waiting, and shows every other frame of a silent fade.
Anything you can hear plays at its own speed, and the guest runs the same frames in the same order.
Check a new title by recording the sound with the setting on and off: the audible part must be as long.

**Tweaks.** Hook the one place where the value is final, for example where a battle's EXP is added up, and
change it there ([MOD_HOOK.md](MOD_HOOK.md)). With every tweak at its first choice nothing may be armed, and
the game must match the stock build frame for frame. What we learned:
- Halving the chance of an encounter per step does not halve the encounters when the chance grows with each
  step. Skip every other encounter instead.
- For speed, use the game's own running, if it has one. Moving the leader faster leaves the party behind.

**Wide picture.** Decide per frame from what the game shows, not from a list of scenes. Then look for:
- a snap to 4:3 while the picture is still lit: change width only on a black screen;
- strips at the sides that lag behind or keep an old picture;
- people who vanish at the old edge, or appear late: their position wraps at 256;
- effects that end at the old edge: windows, fades, flashes, a shake.

## Rules that saved time

- Measure, then change. Find addresses in the code or by watching RAM; never guess one.
- Test at the place where the player saw the fault, with their save, before saying it is fixed.
- Send a picture before an APK.
- Say what was not tested. Bosses and late scenes are easily missed: ask for a save just before one.
- Don't commit ROMs, saves, art taken from the game, or signing keys (in a public repository).
