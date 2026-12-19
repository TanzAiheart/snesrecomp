# Title UI hooks: pointer, synthesized input, state loads, colour filter

Small, opt-in desktop-host facilities for a title that adds its own
interface on top of the game (mouse in menus, accessibility filters). Every
one is off unless the title or the player turns it on, and none of them
touches guest state except through the recorded input word.

## Pointer to field

```c
#include "host_main.h"
int  snesrecomp_desktop_pointer_to_field(float wx, float wy, int *fx, int *fy);
void snesrecomp_desktop_set_pointer_mode(int mode);  /* kSnesPointer_* */
int  snesrecomp_desktop_pointer_mode(void);
```

`snesrecomp_desktop_pointer_to_field` takes a pointer position in window
coordinates (the `x`/`y` of an SDL mouse event, as the title's `handle_event`
hook sees it) and answers the logical field pixel under it:
`0..snesrecomp_desktop_frame_width()-1` by
`0..snesrecomp_desktop_frame_height()-1`. It uses the picture rectangle the
active presenter drew the last frame into, so it follows the window size,
the pixel shape, integer scaling, the title's `compute_viewport` hook and
the high-DPI backing scale. Widescreen columns are part of the field; a
hi-res field's half-width dots are divided out (the answer is in logical
columns). It returns 0, leaving the outputs alone, when the pointer is over
the bars or nothing has been presented yet. A title that draws its menus 4:3
in the middle of a widescreen field subtracts its own pillar:
`x_game = fx - (snesrecomp_desktop_frame_width() - 256) / 2`.

Both presenters record the rectangle: the OpenGL presenter in `EndDraw`
(converted from GL's bottom-left origin), the SDL_Renderer presenter in
`BeginDraw`. The maths is `pointer_map.h` (`SnesPointerMapToField`), tested
by `tests/host/pointer_map_test.c`. A `present_frame` host that presents a
surface whose geometry is not the field's maps that surface itself.

`snesrecomp_desktop_set_pointer_mode` decides whether the OS pointer shows
over the focused game window:

| Mode | Over the picture | Over the bars |
|---|---|---|
| `kSnesPointer_Hidden` (default, today's policy) | hidden | hidden |
| `kSnesPointer_Visible` | shown | shown |
| `kSnesPointer_OverPicture` | shown | hidden |

A host panel (settings, save states, rewind) and an unfocused window always
show it, whatever the mode. The mode is reset to Hidden when the host shuts
down.

## Title inputs before recording

```c
uint32_t (*title_inputs)(uint32_t human);   /* SnesDesktopHostGame */
```

Called once per emulated frame, after the title actions (`PollTitleActions`)
and before the input script, capture input, debug server and mod transforms
are merged. `human` is the word assembled so far, in the canonical layout of
`runner_input.h` (pads in bits 0-11 and 12-23, title actions in 24-29;
use `SnesInputPackSeat`). The return
value is ORed into it, so a synthesized press is recorded by replays, rewind
and run-ahead exactly like a real one, and the guest sees it the same frame.
It is not called while paused or while a panel holds the guest, and it is
**never called in a netplay session** (the peer could not reproduce it).
NULL, the default, changes nothing.

Use it for presses the player asked for through another device: a mouse
click that should become A, a hover that should step the game's own cursor
with d-pad presses. Write RAM only where the game itself would.

## State loaded

```c
void (*on_state_loaded)(int source);   /* SnesDesktopHostGame */
```

Called when a save state has been loaded, so a title can drop what it built
from the timeline the player left: half-spoken text, a lap split, a per-slot
statistics sidecar. `on_reset` cannot tell this apart: it also fires when the
console is reset and whenever a host panel (settings, save states, rewind)
closes over a frozen guest, with or without a load.

| Load | `source` |
|---|---|
| A numbered slot or the quick slot: hotkey, savestate menu, input script, Lua `savestate.loadslot`, debug server | the slot number (quick slot `SNES_SAVESTATE_QUICK_SLOT`) |
| A state file by path: `--load-state`, `--resume-state`, Lua `savestate.load(path)` | `kRtlStateLoadFile` (-1) |
| A rewind commit | `kRtlStateLoadRewind` (-2) |
| Any other in-memory snapshot: a state a netplay session applied, a diagnostics replay checkpoint | `kRtlStateLoadOther` (-3) |

Not reported: a console reset, a panel closed without a load, a load that
failed (the machine is untouched), and the rollbacks run-ahead and netplay
make internally. Those return to a moment the player already saw, and
run-ahead makes one every frame.

It runs on the main thread after the load and after that load's `on_reset`,
before the next frame. A state a netplay session applied is reported at the
start of the next main-loop pass. If several loads happen before a report
(a netplay load, then a hotkey load), one call names the last source.
NULL, the default, changes nothing.

The count and source live in the runtime (`RtlStateLoadCount`,
`RtlStateLoadSource`, `common_rtl.h`). A caller that loads a slot by path
names it first with `RtlNoteStateLoadSource(slot)`, as `RtlSaveLoad` and the
savestate menu do.

## Colour filter (colour-blind daltonization)

```c
#include "snes/color_lut.h"
int snes_color_lut_set_vision(int kind, int strength_percent); /* SNES_VISION_* */
int snes_color_lut_vision(void);
int snes_color_lut_vision_strength(void);
```

`SNES_VISION_NONE` (default) leaves every presented pixel byte-identical.
`SNES_VISION_PROTAN_FIX`, `DEUTAN_FIX` and `TRITAN_FIX` daltonize: they
simulate the deficiency with the full-severity Machado, Oliveira & Fernandes
(2009) matrices in linear light, then move the lost difference into channels
the viewer can still tell apart, scaled by `strength_percent` (0-100,
default 70). `*_SIM` simulates the deficiency, for testing what a player
sees. The filter composes with the `SNESRECOMP_SCREEN` screen models: the
lookup table is built through both steps.

The desktop host applies it at present time only:

- to the presented buffer, after the frozen-frame copy and before the OSD,
  so OSD text and toasts keep their colours;
- to the frozen frame under a host panel, so a change made in the settings
  menu shows at once behind it;
- to the HD Mode 7 jobs' palette, objects and fixed colour on the GPU path,
  so an HD Mode 7 scene is filtered like the rest of the game (a line in
  direct-colour mode and a title's own `render_hd_surface` are not).

The PPU's own buffer, thumbnails, rewind and every hash or dump of guest
state are untouched. Frame dumps and screenshots taken of the presented
frame show the filter. The table quantizes to 5 bits a channel, which is
exact for SNES colour but not for a title's own higher-precision
`present_frame` surface.

Selection, in the order the host applies it (a later step wins):

1. `config.ini` `[Graphics] ColorFilter` (`none`, `protanopia`,
   `deuteranopia`, `tritanopia`, or one of those with `-sim`) and
   `ColorFilterStrength` (0-100, default 70), read at start-up and written
   back only once a file has them or the player sets them;
2. `SNESRECOMP_COLOR_FILTER=none|protan|deutan|tritan|protan-sim|deutan-sim|tritan-sim`
   (the full names work too) and `SNESRECOMP_COLOR_FILTER_STRENGTH=0..100`,
   for testing; an unset variable keeps the config's choice;
3. the title's `on_machine_ready`, which runs after both and may call
   `snes_color_lut_set_vision` from its own options file;
4. the in-game settings rows **COLOUR FILTER** (off and the three
   daltonizing filters) and **FILTER STRENGTH**, shown when the title sets
   `color_filter_supported` in its `SnesDesktopHostGame`. A change applies at
   once, behind the open menu, and is saved to `config.ini`.

`SNESRECOMP_SCREEN=crt|composite|trinitron` selects a screen model the same
way; it now takes effect in the desktop host too.
