#pragma once
/* OpenGL ES 3 presenter with GLSL shader presets (desktop/gles_present.c). */
#include <stdbool.h>
#include <stdint.h>
#include "sdl_compat.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Select the .glsl/.glslp preset to draw with ("" or NULL: none). Safe from
 * any thread; the presenter loads it before its next frame. */
void snesrecomp_gles_set_shader(const char *path);
/* The config file's shader, unless the app already chose one. */
void snesrecomp_gles_set_default_shader(const char *path);
int snesrecomp_gles_shader_active(void);
bool snesrecomp_gles_init(SDL_Window *window, int vsync);
void snesrecomp_gles_destroy(void);
void snesrecomp_gles_output_size(int *w, int *h);
/* argb: the frame (ARGB8888 words). (vx,vy,vw,vh): picture rectangle in
 * window pixels, top-left origin. Swaps the window. */
void snesrecomp_gles_present(const uint8_t *argb, int pitch, int w, int h,
                             int vx, int vy, int vw, int vh, uint32_t capture_frame);
#ifdef __cplusplus
}
#endif
