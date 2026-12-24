# Shaders

The three presets shared by our ports, from the Metal Max Returns app. None is
used until the player picks one.

| Preset | Author, license |
|---|---|
| Sharp Shimmerless | zadpos, public domain |
| CRT Easymode | EasyMode, GPL |
| CRT GDV Mini Ultra Trinitron | guest(r), with work by DariusG, GPL 2 or later |

The programs in `_passes/` are unmodified; each names its author and license.
The GPL text is in `_licenses/`. The GDV shader is a GLSL port of the slang one,
not an official libretro release;
its preset turns the dark corners (vignette) off. `_passes/` is hidden from pickers. Players can
add their own `.glslp` presets beside these.

`native_lines = "true"` is this engine's own key: the preset draws scanlines from
the rows of the picture, so high resolution Mode 7 gives it the console's number
of rows (each the average of the finer ones) and keeps the detail across them.

The fork this branch follows ships eight other presets. They were removed here
on purpose: keep them out when merging it.
