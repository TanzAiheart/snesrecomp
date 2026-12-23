# Picture filters on Android

The GLSL presets in `runner/assets/shaders` (CRT Soft, LCD Grid, Sharp, Warm
Composite, HQ2x/3x/4x, xBRZ) also run on Android, on OpenGL ES 3.

**Status:** all eight run on a Windows PC through ANGLE (OpenGL ES 3.0) and match
the desktop OpenGL picture except at its outermost edge: OpenGL ES 3.0 cannot
clamp to a border colour, so the edge pixel is repeated. The Android build
compiles and links for arm64 and x86_64. It has not been run on a phone yet.

## What the player gets

- No filter chosen: SDL draws the picture exactly as before.
- A filter chosen, in the settings menu or in `config.ini`: the host makes an
  OpenGL ES 3 context on the same window and draws through it.
- The device cannot run it: the plain picture stays, with a message on screen.
- Going back to NONE draws the plain picture through the same context; the next
  start uses SDL again.

RetroArch `.slangp` presets need desktop OpenGL and are not listed on Android.

## Adding it to a port

1. Set `.shader_supported = 1` in the `SnesDesktopHostGame`. A port that turns
   it off for Android has to stop doing that.
2. Put `assets/shaders/` (with `_passes/`, `_lut/` and `_licenses/`) in the
   game's data folder, the one `SNESRECOMP_DATA_DIR` names. Presets are read as
   ordinary files, not from inside the APK, so extract them at first start.
   `tools/build_android.py` leaves `assets/shaders/` out when it packs content.
3. Nothing else: `SNESRECOMP_GLES3_SHADERS` is ON for Android builds and links
   `GLESv3`. `-DSNESRECOMP_GLES3_SHADERS=OFF` builds without it.

A port may keep its own copy of `stb_image`: the engine's is private to its file.

To choose one in `config.ini`:

```ini
[Graphics]
Shader = assets/shaders/crt-soft.glslp
```

## Testing

What to try on a real phone: each filter, changing filters during play, leaving
the app and coming back with a filter on, turning the phone, and speed with
HQ4x and xBRZ, which are the heaviest.

On a PC, `tests/host/gles_present_test.c` runs every preset on ANGLE and saves
the pictures. A whole game can be built with the phone's presenters by passing
`-DSNESRECOMP_GLES3_SHADERS=ON`, `SNESRECOMP_GLES3_INCLUDE_DIR` (a folder with
`GLES3/gl3.h`) and `SNESRECOMP_GLES3_LIBRARY` (an import library for
`libGLESv2.dll`). Run it with `SDL_OPENGL_ES_DRIVER=1`,
`SDL_VIDEO_FORCE_EGL=1` and `Renderer = opengles2`.
