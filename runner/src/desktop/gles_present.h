#pragma once
/*
 * gles_present.h -- GLSL picture presets on OpenGL ES 3 (Android).
 *
 * The host draws with SDL_Renderer on Android. While a preset is chosen it
 * hands the window to this presenter instead: its own ES 3 context on the same
 * window, the frame uploaded as one texture, the preset run by glsl_shader.c.
 * Everything that can fail (no ES 3 context, a preset that does not compile)
 * fails in SnesGlesPresent_Open, before anything has changed.
 */
#include <stdbool.h>
#include <stdint.h>

#include "sdl_compat.h"
#include "snes/hd_jobs.h"

/* A frame and where it goes. All pixels are XRGB/ARGB8888. */
typedef struct SnesGlesFrame {
  const uint32_t *pixels;        /* w pixels a row */
  int w, h;
  int out_w, out_h;              /* the window, in pixels */
  int x, y, view_w, view_h;      /* the picture in it, y from the top */
  bool linear;                   /* used when no preset is loaded */
  const uint32_t *blur;          /* blurred borders, or NULL */
  int blur_w, blur_h;
  const uint32_t *overlay;       /* premultiplied, over the picture, or NULL */
  int overlay_w, overlay_h;
  /* The frame's Mode 7 rows to draw at `hd_scale` times the detail, or NULL;
   * used after SnesGlesPresent_SetHd(true). `hd_osd` is w x h, premultiplied. */
  const SnesHdFrame *hd;
  const uint32_t *hd_osd;
  unsigned hd_scale;
} SnesGlesFrame;

/* Make an ES 3 context on `window` and build `preset`. On success the context
 * is current. On failure nothing is left behind and the caller's own renderer
 * is still usable. */
bool SnesGlesPresent_Open(SDL_Window *window, const char *preset);
void SnesGlesPresent_Close(void);
bool SnesGlesPresent_Active(void);

/* Another preset, or none (NULL or ""): then the plain picture is drawn. False
 * when the preset could not be built; the plain picture is drawn then too. */
bool SnesGlesPresent_SetShader(const char *preset);
bool SnesGlesPresent_ShaderLoaded(void);

/* High resolution Mode 7 (hd_gpu.h). Builds its programs now, not in play.
 * False when the device cannot run it; frames are then drawn as they are. */
bool SnesGlesPresent_SetHd(bool on);
bool SnesGlesPresent_HdReady(void);
/* Replacement art for its maps (mode7_art.h) from a file, or NULL for none.
 * Read once and kept until another file is asked for. False when it cannot be
 * used; the game's own art is drawn then. */
bool SnesGlesPresent_SetHdArt(const char *path, int soft);
/* Which parts to redraw, and how: see SnesHdLook in hd_gpu.h. A sky of 3, 4 or 5
 * is 1 with light, medium or strong beams. */
void SnesGlesPresent_SetHdLook(int map, int sky, int sprites);

/* The app came back and Android had thrown its GL contexts away. Drops every
 * handle without touching GL; call Open again. */
void SnesGlesPresent_ContextLost(void);

void SnesGlesPresent_SetSwapInterval(int interval);
int SnesGlesPresent_SwapInterval(void);          /* -2 unknown */

void SnesGlesPresent_Draw(const SnesGlesFrame *frame);
/* The drawn frame, top row first, RGBA. Call between Draw and Swap. */
bool SnesGlesPresent_Read(uint32_t *rgba, int w, int h);
void SnesGlesPresent_Swap(void);
