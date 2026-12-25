# Shared GPU Mode 7

Desktop hosts default to high-resolution Mode 7 at **8x**, with a single
**High-resolution Mode 7** feature offering integer scales **1..64**. These
are local presentation settings, not guest memory or simulation state.

```ini
[Graphics]
Mode7Enabled = 1
Mode7Scale = 8
```

Auto presentation uses desktop OpenGL when available. Explicit renderer choices
remain explicit. Unsupported scenes/devices use native output; the default
never starts an expanded CPU renderer. SDL and builds with
`SNESRECOMP_HD_GPU=OFF` retain native rendering; Android is below. Ordinary 2D frames allocate no
HD packet or GPU source cache. Frame blending currently uses native output.

## Capture and presentation

`SnesHdCapture` lazily captures an ordinary PPU frame at its first Mode 7 row.
It owns source images, palettes, native pixels, transforms and composition
metadata. Reset/load discards the published packet. Detached/guest-scoped
rendering cannot publish into the live presenter.

Custom compositors publish through `SnesDesktopHostGame.hd_frame`; their native
output, camera and widescreen policy remain authoritative. Do not stretch the
stock PPU packet over a different game-owned image. Prepared affine cameras and
owned character maps use the same job contract as register-based PPU rows.

`SnesHdGpuRender` owns a bounded offscreen target. VRAM/maps stay resident and
are uploaded when their content changes. CPU preparation/uploads depend on
native scene dimensions, not the square of the resolution scale. Nearest
presentation evaluates exact visible centers of the requested raster at window
resolution, equivalent to a full raster followed by nearest sampling. It does
not create a giant 64x intermediate the window cannot show. Linear filtering
and shader presets retain a bounded full target because they inspect adjacent
texels. Hardware/memory admission may lower that target.

Foreground opacity is explicit premultiplied alpha, retaining opaque black
HUD/OSD pixels. The presenter restores caller GL state and preserves native
frames for debugging, snapshots, rewind and unsupported rows. GL3.3 handles
register jobs; interpolated double-precision camera jobs require GL4. The
portable bounded ROI consumer remains available as a reference/host fallback.

## Android (OpenGL ES 3)

`SNESRECOMP_GLES3_SHADERS` builds compile the same renderer for ES 3, drawn by the
presenter that runs shader presets (`gles_present.c`). It is off until the app menu
asks (`kSnesAndroid_Mode7`); a title shows the choice by naming its scenes in
`GameMenu.Host.mode7Name()`. `Mode7Enabled` is ignored there.

- ES 3 has no doubles. Rows are stepped in fixed point (20 fraction bits), up to
  4094 samples a row. Against the CPU reference 0.09% of samples differ, all at a
  texel's edge.
- Without a preset the picture has its size on screen. With one it is the smallest
  whole multiple of the frame that covers the screen.
- A preset with `native_lines = "true"` draws scanlines from the picture's rows, so
  it gets the console's number of rows, each the average of the finer ones.
- Opening the menu runs one more frame with its rows kept, so the choice shows
  behind the menu.
- Keeping the rows cost 0.8 ms a frame on a PC. Not measured on a phone.

## Parts with their own look

`SnesHdLook` (`hd_gpu.h`) chooses for the map, the sky and the sprites separately; on
Android they come in one `kSnesAndroid_Mode7` value: map | sky << 4 | sprites << 8.

- **Sky:** rows where BG1 has a 2x2 mosaic, such as a map drawn again as a ceiling.
  Vanilla keeps the console's dots. Redrawn, they lose the mosaic. They are only
  captured once `SnesHdCaptureSetMosaic` asks, and never join the ground's camera fit.
  A sky made of tiles in another mode is not one of these rows.
  Smooth+, ++ and +++ (`beams` 1, 3 and 8) blend the map's dots along the view with that
  many dots each way, never sideways: the steps between rows of dots go, the beams' edges
  stay. The view's direction is the map axis that changes least along a row. It needs
  the fixed-point camera rows of OpenGL ES; elsewhere it looks like Smooth.
- **Sprites:** a sprite is never scaled, so there is no detail to add. Smooth rounds
  its corners with the Scale2x rule, twice: no colour is mixed. Sharp uses the art's
  figures.
- **Light:** a fixed colour, or colour 0, that changes from row to row by at most 5 of
  31 levels becomes an even fade, computed in 8 bits. It goes with the map's Smooth
  and Sharp; for the sky's colour 0, with the sky's.
- A part that stays Vanilla shows exactly the console's dots, whatever the others do.

## Replacement art

A port can offer other art for its Mode 7 maps, as a file the player adds
(`mode7_art.c` has the format; `GameMenu.Host.mode7Art()` returns the file). The menu
then sends `kSnesAndroid_Mode7` with 2, or 3, 4 or 5 for the soft, softer and softest variants, and the file's path.
The sky and the sprites have choices of their own in the same request (next section).

- Art is looked up by a tile and its eight neighbours, not by place. Maps may stream
  in, scroll and change. A set belongs to the map's 256 characters, by hash.
- It is stored as the difference from the game's colour, so fades and colour math
  still apply. A palette that animates has a set for each step, and the nearest one is
  used. When none is near, the game's own art is drawn.
- A dot can be marked soft (255): variants 3 to 5 apply half its difference. Marked
  128, it takes half in variant 3 and a quarter in 4 and 5; marked 64, half in 5 only.
- Figures replace whole sprites, matched dot by dot.
- Cells are looked up again only when the map or the step of the palette changes.
- The renderer needs two more texture units (11) and one texture 2048 wide.

`tests/test_mode7_art.py` covers the file and the lookups. Whoever makes the art
keeps it: no art belongs in this repository.

## Qualification and consumers

- CPU checks cover native identity, owned-source isolation, lazy capture,
  bounds, fallback, sprites, windows/color math and fractional scanout.
- GPU checks compare 504 ROIs and 252 visible-sample cases at 1/2/3/4/16/32/64x,
  plus shared-target, foreground and GL-state checks.
- F-Zero publishes prepared cameras/course maps through this shared backend.
  The owner approved the 32x/64x interactive preview on 2026-10-30. This is
  responsiveness/visual evidence, not a measured percentage gain or
  qualification of every GPU or the original Xbox.
- Super Metroid can adapt its existing rotating Mode 7 scenes while retaining
  adaptive widescreen, native HUD and 2D composition. Its adapter needs its own
  consumer qualification.
- Mega Man X's custom scene compositor handles Mode 1. No useful Mode 7 scene
  has been established for a dedicated adapter. Raising a setting or changing
  a pin alone does not establish a visual upgrade.

Tests: `tests/ppu/ppu_mode7_hd_test.c`, `ppu_hd_gpu_test.c` and
`hd_host_mod_test.c`. Retain portable/native fallbacks under the same interface.
The optional `python tests/ppu/validate_hd_glsl.py --validator <glslangValidator>`
check compiles and links the real GL3.3 register and GL4 camera shaders with
Khronos's reference compiler. A permissive driver can accept invalid GLSL:
the reserved identifier `half` previously disabled HD on stricter compilers.
No new netplay feature or simulation-profile negotiation is introduced:
presentation jobs do not affect the guest, and peers can present locally at
different resolutions without changing simulation.
