# Rumble

A SNES game has no rumble, but it says when something happens: it asks for a sound effect.
`runner/src/desktop/snes_rumble.h` turns those requests into rumble. The title adds a table and one hook.

## Finding the effects

1. Find the routine that every sound request passes through. Log writes to the sound queue in
   work RAM, or to `$2140-$2143`, and follow them up to the common routine. The queue is
   better than the ports: a game may drain it several times a frame.
2. Hook it: `entry_hook` in `recomp/bank*.cfg` for compiled code, and
   `interp_bridge_add_pre_opcode_hook` for interpreted code. Both only read registers.
3. Play saves by script ([tools/playtest](../tools/playtest/README.md)) with `SNES_RUMBLE_LOG=1`,
   and look at a screenshot of the frame of each number. Put only effects into the table that you
   have seen. Leave out cursor moves and text.

```c
static const SnesRumbleEffect kRumble[256] = {
  [0x04] = { 1, 0xD000, 0x9000, 12, "party takes a hit" },   /* event bit, low, high, frames */
  [0x24] = { 2, 0xC000, 0x8000, 18, "fire attack" },
};
static void SawSound(CpuState *cpu, uint32_t pc) { SnesRumbleRequest((uint8_t)cpu->A, (uint8_t)cpu->Y); }

SnesRumbleStart(kRumble);     /* on_machine_ready */
SnesRumbleTick();             /* after_run_frame */
SnesRumbleStop();             /* on_reset, on_shutdown */
```

Good values: 4 to 7 frames for a light hit, 12 for damage taken, 14 to 18 for a big spell, 2 for a menu tick.

## In the app

Return the events' names from `GameMenu.Host.rumbleEvents()`, in the order of their bits. The Controls
tab then has **Rumble** (Off, Soft, Standard, Strong) and a switch for each event.
`SnesGameActivity` does the rest: a controller with motors rumbles, else the device does, and a pause
or an open menu stops it. The manifest needs `android.permission.VIBRATE`, which the template has.
On a PC the SDL gamepads rumble; `SnesRumbleSetLevel` and `SnesRumbleSetEvents` are for the title to call.
