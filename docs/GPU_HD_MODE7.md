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
asks (`kSnesAndroid_Mode7`) for a look of the player's pack (next sections).
`Mode7Enabled` is ignored there.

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

## A pack's looks

The app has no looks of its own. The player adds one file, the pack, with all of it:

- the replacement art (below),
- the fragment shader that draws the looks (`tools/mode7_pack/looks.glsl` is the source;
  `SnesHdGpuCreateWith` builds the renderer from it),
- the menu: the settings' names, choices, explanations and values (`MenuPack.java`).

A title returns the file from `GameMenu.Host.pack()`. Without it, or with a file that lacks
the last two, the menu shows none of this and scenes stay as the console draws them. The
renderer's own shader knows no looks. So a new look, name or strength is a new pack, not a new app.

The menu is text, tabs between the fields: `setting, key, name`, then a line for each
choice: `id, value, name, explanation`. Ids are what is stored, so keep them. The chosen
values are combined with OR and sent as one `kSnesAndroid_Mode7` value:

| Bits | Meaning (`SnesHdLook`) |
|---|---|
| 0-1 | map: 0 native, 1 redrawn, 2 with the art |
| 2-3 | ground: 0 the game's curve, otherwise true perspective (Terranigma's pack sends 3). Passed on as part of `map`; only the shader reads it |
| 4-7 | the art's soft variant, 0 to 3 |
| 8-11 | sky, like the map |
| 12-15 | sprites: 0 native, 1 rounded corners, 2 the art's figures |
| 16 | even light |
| 17 | use the art |
| 20-27 | beams, up to 16 |

What the renderer prepares for the shader stays in `hd_gpu.c`: the light's levels, the
sprites' plane and the art's textures. The parts:

- **Sky:** rows where BG1 has a 2x2 mosaic, such as a map drawn again as a ceiling.
  Vanilla keeps the console's dots. Redrawn, they lose the mosaic. They are only
  captured once `SnesHdCaptureSetMosaic` asks, and never join the ground's camera fit.
  A sky made of tiles in another mode is not one of these rows.
  `beams` blends the map's dots along the view with that
  many dots each way, never sideways: the steps between rows of dots go, the beams' edges
  stay. The view's direction is the map axis that changes least along a row. It needs
  the fixed-point camera rows of OpenGL ES; elsewhere it looks like Smooth.
- **Ground:** a map drawn as the inside of a ball runs away at the bottom. `unbend` in the
  shader levels its enlarging off below the row the map turns about. Fixed-point rows only,
  not for a turned map, and only where the enlarging speeds up towards the viewer. It also
  works on a native map, by whole console dots.
- **Sprites:** a sprite is never scaled, so there is no detail to add. Smooth rounds
  its corners with the Scale2x rule, twice: no colour is mixed. Sharp uses the art's
  figures.
- **Light:** a fixed colour, or colour 0, that changes from row to row by at most 5 of
  31 levels becomes an even fade, computed in 8 bits. For the sky's colour 0 it goes
  with the sky's look.
- A part that stays Vanilla shows exactly the console's dots, whatever the others do.

## Replacement art

The art for the maps, in the same file (`mode7_art.c` has the format).

- Art is looked up by a tile and its eight neighbours, not by place. Maps may stream
  in, scroll and change. A set belongs to the map's 256 characters, by hash.
- It is stored as the difference from the game's colour, so fades and colour math
  still apply. A palette that animates has a set for each step, and the nearest one is
  used. When none is near, the game's own art is drawn.
- A dot can be marked soft (255): soft variants 1 to 3 apply half its difference. Marked
  128, it takes half in variant 1 and a quarter in 2 and 3; marked 64, half in 3 only.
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
