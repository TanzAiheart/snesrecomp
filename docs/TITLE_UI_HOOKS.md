# Title UI hooks: pointer, synthesized input, colour filter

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
