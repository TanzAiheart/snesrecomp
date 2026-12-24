# Sound timing readout

Shows how late a sound effect is heard, in the app menu under Audio. A port
offers it by returning true from `GameMenu.Host.hasSoundTiming()` and calling
`SoundTimingFrame(effect, voices)` (`desktop/sound_timing.h`) after every frame:
the effect number its sound driver was sent in that frame, 0 for none, and the
S-DSP voices effects play on.

| Line | From | To |
|---|---|---|
| BUTTON-GAME | the last press, at most a second before, counted for one effect only | the frame asking for the effect |
| GAME-APP | that frame | the block with the voice's first sample is handed to SDL |
| APP-HEARD | that block | the speaker |
| TOTAL | the sum | |

APP-HEARD cannot be read from SDL's own stream. `android_audio_probe.c` opens a
second, silent one the same way, compares the frames written with the frame
Android reports as heard, and adds SDL's two queued blocks. It is an estimate,
and as good as the phone's report: some Bluetooth devices leave out their own
delay. The bottom line names the output and whether Android granted its FAST
path or the SLOW one. Elsewhere APP-HEARD is unknown.

A white square flashes when the game asks, a green one when the sound should be
heard, so a video of the screen can be checked against its own sound track.
The panel keeps to effects a button caused, so a landing does not replace its
jump. Every effect is also written to the run log as `[sound] ...`.

When the output changes (headphones on or off) the menu waits 1.5 s and has the
host reopen its stream: one opened during the switch stays on the slow path.
