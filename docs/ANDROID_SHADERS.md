# Shaders on Android

The GLSL presets run on Android through an OpenGL ES 3 context
(`runner/src/desktop/gles_present.c`, the preset code is `glsl_shader.c` as on
desktop). It is made only when a preset is chosen: until then the picture is drawn
by SDL_Renderer exactly as without this. After choosing Off the ES 3 presenter
stays, drawing the plain picture, until the next start.

A preset that does not build on the device, or a device without ES 3, leaves the
plain picture; the menu says so and forgets the choice. When Android has thrown
the context away in the background, it is made again on return.

Presets are written for GLSL ES 3.00 and desktop GLSL 3.30 alike: a `#version`
line that is not an ES one is replaced. ES lacks clamping to a border colour
(edge is used) and 32-bit float targets (16-bit is used).

## In a title

- Pack the presets, their `_passes/` and `_licenses/GPL-2.0.txt` from
  `runner/assets/shaders`. An `ignoreAssetsPattern` that keeps names starting with
  `_` is needed: the default one drops `_passes`.
- Before `SDLActivity.onCreate`, write them to `<files>/assets/shaders/`.
- The app menu then has its Shader row ([APP_MENU.md](APP_MENU.md)).

`-DSNESRECOMP_GLES3_SHADERS=OFF` leaves it all out.
