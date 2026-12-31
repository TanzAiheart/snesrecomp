# Playing a port by script, and comparing builds

| Tool | What it does |
|---|---|
| `compare_builds.py` | runs two builds with the same saves and buttons and compares every captured frame |
| `random_input.py <seed> <frames>` | random buttons, the same for the same seed |
| `walk_input.py <seed> <frames> [heading]` | walks far and taps A and B: finds and plays random battles in an RPG |
| `libretro_run.py` | plays the same script on a libretro core (bsnes, snes9x) as the reference |

An input script has one line per change: `<frame> <BUTTON[+BUTTON]>`, `-` to let go.

## Is the new build right?

```sh
P=snesrecomp/tools/playtest
python3 $P/walk_input.py 7 5000 > in.txt
python3 $P/compare_builds.py --a old/Game --b new/Game --rom game.sfc --out out1 --run save.srm:in.txt
```

Use it after every engine update, analysis change or regeneration. Start from
power-on with battery saves, not save states: a state belongs to the build that wrote it,
and resuming from one hides timing faults. The script must first load the save from the title
screen; write that part once by hand and shift the random part behind it. Take
saves from early, middle and late in the game, and give half the runs battle input.

## Which part of the engine is wrong?

Run the same build on both sides and turn one thing off on one of them:

| `--b-env` | Turns off |
|---|---|
| `SNESRECOMP_LLE_BOUNCE=0` | compiled code: everything is interpreted |
| `SNESRECOMP_AOT_RESUME=0` | going on compiled after a frame's deadline |
| `SNESRECOMP_IDLE_FF=0` | skipping idle loops |

If the interpreted run is right and the compiled one is not, `SNESRECOMP_ORACLE_FRAMES=1`
([ORACLE.md](../../docs/ORACLE.md)) names the first frame and routine that differ. That took
one run of 1,100 frames for a fault that looked like a random freeze.

## Speed

Both games of a pair run at once, so the two times compare fairly, but they are
not the speed of either alone. A PC's time says little about a phone's.

## Look at the pictures, not only the score

Two builds that both sit on the title screen match perfectly and prove nothing.
Before trusting a result, open a few late screenshots from every run and check
that the save loaded. Input timed for one version of a game can miss in another:
a translation patch that adds credits screens moves the load by hundreds of
frames. Give each version its own load presses.
