/* OpenGL ES 3 presenter with RetroArch-format GLSL shader presets.
 *
 * Mobile builds draw through SDL's GLES2 renderer, which cannot run custom
 * shaders. This presenter owns a GLES 3 context instead and runs the shared
 * preset renderer (glsl_shader.c) on it, so .glsl and .glslp shaders work on
 * Android. With no shader selected it draws the frame with nearest sampling,
 * like the SDL renderer.
 *
 * Desktop builds may compile it too (SNESRECOMP_GLES_PRESENTER) to test the
 * same code on a desktop GL 3.3 context; there the shaders are still compiled
 * as GLSL ES 3.00, so the test covers the mobile shader dialect. */
#include "gl_core_3_1.h"
#include "glsl_shader.h"
#include "gles_present.h"
#include "headless_capture.h"
#include "sdl_compat.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static SDL_GLContext s_ctx;
static SDL_Window *s_window;
static unsigned s_vao, s_vbo, s_prog, s_tex;
static int s_tex_w, s_tex_h;
static uint8_t *s_rgba;
static size_t s_rgba_cap;
static GlslShader *s_shader;
static char s_loaded_path[1024];
static int s_failed_path;           /* last path failed: do not retry each frame */

static SDL_Mutex *s_lock;
static char s_pending_path[1024];
static volatile int s_pending = 1;  /* read the requested path at first frame */
static int s_path_set;              /* the app chose a shader: keep it over config */

void snesrecomp_gles_set_shader(const char *path) {
  if (!s_lock) s_lock = SDL_CreateMutex();
  SDL_LockMutex(s_lock);
  snprintf(s_pending_path, sizeof s_pending_path, "%s", path ? path : "");
  s_pending = 1;
  s_path_set = 1;
  SDL_UnlockMutex(s_lock);
}

void snesrecomp_gles_set_default_shader(const char *path) {
  if (!s_lock) s_lock = SDL_CreateMutex();
  SDL_LockMutex(s_lock);
  if (!s_path_set) {
    snprintf(s_pending_path, sizeof s_pending_path, "%s", path ? path : "");
    s_pending = 1;
  }
  SDL_UnlockMutex(s_lock);
}

int snesrecomp_gles_shader_active(void) { return s_shader != NULL; }

static const char kVs[] =
    "#version 300 es\n"
    "in vec2 pos; in vec2 uv; out vec2 v_uv;\n"
    "void main(){ v_uv=uv; gl_Position=vec4(pos,0.0,1.0); }\n";
static const char kFs[] =
    "#version 300 es\n"
    "precision mediump float; in vec2 v_uv; out vec4 color; uniform sampler2D tex;\n"
    "void main(){ color=vec4(texture(tex,v_uv).rgb,1.0); }\n";

static unsigned compile(unsigned type, const char *src) {
  unsigned s = glCreateShader(type);
  glShaderSource(s, 1, &src, NULL);
  glCompileShader(s);
  GLint ok = 0; glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
  if (!ok) {
    char log[512] = {0}; glGetShaderInfoLog(s, sizeof log, NULL, log);
    fprintf(stderr, "[gles] passthrough shader: %s\n", log);
    glDeleteShader(s); return 0;
  }
  return s;
}

bool snesrecomp_gles_init(SDL_Window *window, int vsync) {
  s_window = window;
  s_ctx = SDL_GL_CreateContext(window);
  if (!s_ctx) { fprintf(stderr, "[gles] no GL context: %s\n", SDL_GetError()); return false; }
  SDL_GL_MakeCurrent(window, s_ctx);
#ifndef SNESRECOMP_GLES_NATIVE
  if (!ogl_LoadFunctions()) { fprintf(stderr, "[gles] GL loader failed\n"); return false; }
#endif
  SDL_GL_SetSwapInterval(vsync);
  unsigned vs = compile(GL_VERTEX_SHADER, kVs), fs = compile(GL_FRAGMENT_SHADER, kFs);
  if (!vs || !fs) return false;
  s_prog = glCreateProgram();
  glAttachShader(s_prog, vs); glAttachShader(s_prog, fs);
  glBindAttribLocation(s_prog, 0, "pos"); glBindAttribLocation(s_prog, 1, "uv");
  glLinkProgram(s_prog);
  glDeleteShader(vs); glDeleteShader(fs);
  GLint ok = 0; glGetProgramiv(s_prog, GL_LINK_STATUS, &ok);
  if (!ok) { fprintf(stderr, "[gles] passthrough link failed\n"); return false; }
  static const float quad[16] = { -1,-1, 0,1,  1,-1, 1,1,  -1,1, 0,0,  1,1, 1,0 };
  glGenVertexArrays(1, &s_vao); glBindVertexArray(s_vao);
  glGenBuffers(1, &s_vbo); glBindBuffer(GL_ARRAY_BUFFER, s_vbo);
  glBufferData(GL_ARRAY_BUFFER, sizeof quad, quad, GL_STATIC_DRAW);
  glBindBuffer(GL_ARRAY_BUFFER, 0);
  glGenTextures(1, &s_tex);
  glBindTexture(GL_TEXTURE_2D, s_tex);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  glBindTexture(GL_TEXTURE_2D, 0);
  if (!s_lock) s_lock = SDL_CreateMutex();
  return true;
}

void snesrecomp_gles_destroy(void) {
  if (!s_ctx) return;
  if (s_shader) { GlslShader_Destroy(s_shader); s_shader = NULL; }
  if (s_tex) glDeleteTextures(1, &s_tex);
  if (s_vbo) glDeleteBuffers(1, &s_vbo);
  if (s_vao) glDeleteVertexArrays(1, &s_vao);
  if (s_prog) glDeleteProgram(s_prog);
  s_tex = s_vbo = s_vao = s_prog = 0; s_tex_w = s_tex_h = 0;
  SDL_GL_DestroyContext(s_ctx);
  s_ctx = NULL;
  free(s_rgba); s_rgba = NULL; s_rgba_cap = 0;
}

void snesrecomp_gles_output_size(int *w, int *h) {
  *w = *h = 0;
  if (s_window) SDL_GetWindowSizeInPixels(s_window, w, h);
}

static void apply_pending_shader(void) {
  if (!s_pending) return;
  char path[1024];
  SDL_LockMutex(s_lock);
  snprintf(path, sizeof path, "%s", s_pending_path);
  s_pending = 0;
  SDL_UnlockMutex(s_lock);
  if (!strcmp(path, s_loaded_path) && (s_shader || !path[0] || s_failed_path)) return;
  if (s_shader) { GlslShader_Destroy(s_shader); s_shader = NULL; }
  snprintf(s_loaded_path, sizeof s_loaded_path, "%s", path);
  s_failed_path = 0;
  if (!path[0]) return;
  s_shader = GlslShader_CreateFromFile(path);
  glBindVertexArray(s_vao);
  if (!s_shader) {
    s_failed_path = 1;
    fprintf(stderr, "[gles] shader '%s' failed to load; drawing without it\n", path);
  } else {
    fprintf(stderr, "[gles] shader '%s' loaded\n", path);
  }
}

void snesrecomp_gles_present(const uint8_t *argb, int pitch, int w, int h,
                             int vx, int vy, int vw, int vh, uint32_t capture_frame) {
  SDL_GL_MakeCurrent(s_window, s_ctx);
  apply_pending_shader();
  int out_w = 0, out_h = 0;
  snesrecomp_gles_output_size(&out_w, &out_h);

  /* The frame is ARGB8888 words (B,G,R,A bytes); GLES has no BGRA upload in
   * core, so swizzle to RGBA. The SNES frame's alpha byte is zero: force it
   * opaque. */
  size_t need = (size_t)w * h * 4;
  if (need > s_rgba_cap) { free(s_rgba); s_rgba = malloc(need); s_rgba_cap = s_rgba ? need : 0; }
  if (!s_rgba) return;
  for (int y = 0; y < h; y++) {
    const uint8_t *src = argb + (size_t)y * pitch;
    uint8_t *dst = s_rgba + (size_t)y * w * 4;
    for (int x = 0; x < w; x++, src += 4, dst += 4) {
      dst[0] = src[2]; dst[1] = src[1]; dst[2] = src[0]; dst[3] = 255;
    }
  }
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, s_tex);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
  if (w != s_tex_w || h != s_tex_h) {
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, s_rgba);
    s_tex_w = w; s_tex_h = h;
  } else {
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, s_rgba);
  }

  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glViewport(0, 0, out_w, out_h);
  glDisable(GL_BLEND);
  glClearColor(0, 0, 0, 1);
  glClear(GL_COLOR_BUFFER_BIT);
  glBindVertexArray(s_vao);
  /* SDL viewports are top-left based; GL's origin is the bottom-left. */
  int gl_y = out_h - (vy + vh);
  if (s_shader) {
    GlTextureWithSize image = { s_tex, (uint16)w, (uint16)h };
    GlslShader_Render(s_shader, &image, vx, gl_y, vw, vh);
    /* Shaders that read previous frames swap textures; keep ours. */
    if (image.gl_texture != s_tex && image.gl_texture) glDeleteTextures(1, &image.gl_texture);
  } else {
    glViewport(vx, gl_y, vw, vh);
    glUseProgram(s_prog);
    glUniform1i(glGetUniformLocation(s_prog, "tex"), 0);
    glBindTexture(GL_TEXTURE_2D, s_tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glBindBuffer(GL_ARRAY_BUFFER, s_vbo);
    glEnableVertexAttribArray(0); glEnableVertexAttribArray(1);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 16, (void *)0);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 16, (void *)8);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glDisableVertexAttribArray(0); glDisableVertexAttribArray(1);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glUseProgram(0);
  }

  if (capture_frame && HeadlessCapture_FrameWanted(capture_frame) && out_w > 0 && out_h > 0) {
    uint8_t *px = malloc((size_t)out_w * out_h * 4), *flip = malloc((size_t)out_w * out_h * 4);
    if (px && flip) {
      glReadPixels(0, 0, out_w, out_h, GL_RGBA, GL_UNSIGNED_BYTE, px);
      for (int y = 0; y < out_h; y++) {
        const uint8_t *s = px + (size_t)(out_h - 1 - y) * out_w * 4;
        uint8_t *d = flip + (size_t)y * out_w * 4;
        for (int x = 0; x < out_w; x++, s += 4, d += 4) { d[0] = s[2]; d[1] = s[1]; d[2] = s[0]; d[3] = 255; }
      }
      HeadlessCapture_Present(flip, out_w * 4, out_w, out_h, 0, 0, out_w, out_h, capture_frame);
    }
    free(px); free(flip);
  }
  SDL_GL_SwapWindow(s_window);
}
