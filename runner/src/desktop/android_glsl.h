/* Android GLES2 runtime for libretro GLSL shader presets (.glslp).
 *
 * This is the framework half of Android shader support: it loads a preset
 * file (bundled by the game or supplied by the user), compiles its passes
 * for OpenGL ES 2.0, and renders the SNES frame through the pass chain into
 * the present rect of SDL's "opengles2" renderer. It does not bundle any
 * shader files itself; the game supplies paths.
 *
 * The preset parser and scale math in this header are plain C with no GL
 * dependency so they can be unit-tested on a desktop host. The GL runtime
 * entry points are only functional on Android (or when
 * ANDROID_GLSL_ENABLE_GL is defined for a test harness with GLES2 headers);
 * elsewhere they are inert stubs that report "unavailable".
 *
 * Threading: every runtime entry point below is emulation-thread only,
 * except the diagnostics/parameter snapshots, which android_host.c copies
 * under a mutex for the UI thread. Request queueing lives in android_host.
 */
#pragma once
#include <stdbool.h>
#include <stdint.h>

enum {
  kAndroidGlslMaxPasses = 20,
  kAndroidGlslMaxParams = 64,
  kAndroidGlslMaxTextures = 16,
};

enum AndroidGlslScaleType {
  kAndroidGlslScaleNone = 0,     /* source for intermediate, viewport for last */
  kAndroidGlslScaleSource = 1,
  kAndroidGlslScaleViewport = 2,
  kAndroidGlslScaleAbsolute = 3,
};

enum AndroidGlslWrapMode {
  kAndroidGlslWrapClampToEdge = 0,
  kAndroidGlslWrapRepeat = 1,
  kAndroidGlslWrapMirroredRepeat = 2,
  /* clamp_to_border has no GLES2 equivalent; the parser maps it to
   * clamp_to_edge and records the substitution in the preset notes. */
};

/* Shader selection kinds, shared with android_host.h / the JNI bridge. */
enum AndroidShaderKind {
  kAndroidShaderNone = 0,          /* base Filter row (nearest/linear) only */
  kAndroidShaderSharp = 1,         /* clean-room sharp-shimmerless prescale */
  kAndroidShaderBundledPreset = 2, /* .glslp shipped with the game */
  kAndroidShaderUserPreset = 3,    /* .glslp supplied by the user */
};

typedef struct AndroidGlslPassDesc {
  char shader_rel[512];   /* as written in the preset */
  char shader_path[1024]; /* resolved against the preset directory */
  char alias[64];         /* aliasN, "" when unset */
  int filter_linear;      /* -1 unset (nearest), 0 nearest, 1 linear */
  int scale_type_x, scale_type_y; /* enum AndroidGlslScaleType */
  float scale_x, scale_y;
  int wrap_mode;          /* enum AndroidGlslWrapMode */
  int float_framebuffer;  /* rendered as RGBA8 on GLES2 (noted) */
  int srgb_framebuffer;   /* rendered as RGBA8 on GLES2 (noted) */
  int mipmap_input;
  int frame_count_mod;
} AndroidGlslPassDesc;

typedef struct AndroidGlslParamDesc {
  char id[64];
  char label[128];        /* from #pragma parameter, "" until seen */
  float default_value;    /* #pragma default (or preset override) */
  float min_value, max_value, step;
  float value;            /* current effective value */
  int has_pragma;         /* a #pragma parameter line defined this id */
  int has_preset_value;   /* preset file overrode the value */
  float preset_value;
  int explicit_user;      /* user set it through the param API */
  int curvature_forced;  /* warp/curvature id forced to 0 at load */
} AndroidGlslParamDesc;

typedef struct AndroidGlslTextureDesc {
  char id[64];
  char path_rel[512];
  char path[1024];        /* resolved against the preset directory */
  int linear;
  int wrap_mode;
  int mipmap;
} AndroidGlslTextureDesc;

typedef struct AndroidGlslPreset {
  char preset_path[1024];
  int n_pass;
  AndroidGlslPassDesc passes[kAndroidGlslMaxPasses];
  int n_params;
  AndroidGlslParamDesc params[kAndroidGlslMaxParams];
  int n_textures;
  AndroidGlslTextureDesc textures[kAndroidGlslMaxTextures];
  int feedback_pass;      /* -1 unset; see notes when present */
  char notes[1536];       /* non-fatal substitutions / unsupported keys */
  char error[512];        /* fatal parse error, "" on success */
} AndroidGlslPreset;

/* Parse a .glslp preset (or a single .glsl file as a one-pass preset).
 * Fills *out (zeroed first). Returns true on success; on failure out->error
 * says why. Does not read the pass shader files; call
 * android_glsl_preset_load_params() (or the runtime loader) for #pragma
 * parameter definitions. */
bool android_glsl_parse_preset_file(const char *path, AndroidGlslPreset *out);

/* Merge #pragma parameter definitions found in one shader source text into
 * the preset's parameter list (first definition of an id wins for
 * label/range). */
void android_glsl_parse_pragma_params(const char *source, AndroidGlslPreset *preset);

/* Apply effective values: preset override, else #pragma default, clamped to
 * the declared range. Ids containing "warp" or "curvature"
 * (case-insensitive) are then forced to 0 -- screen curvature is off unless
 * the user explicitly sets the parameter after load through
 * android_glsl_set_param(). Explicit user values already recorded in
 * explicit_values (parallel arrays, may be NULL) win over everything,
 * including the curvature forcing. */
void android_glsl_preset_apply_defaults(AndroidGlslPreset *preset,
    const char *const *explicit_ids, const float *explicit_values,
    int n_explicit);

/* Find a parameter by id, or NULL. */
AndroidGlslParamDesc *android_glsl_preset_find_param(
    AndroidGlslPreset *preset, const char *id);

/* Output size of one pass. Intermediate passes follow their scale rules;
 * the last pass always renders at the present-rect (viewport) size, as in
 * RetroArch. Results are clamped to [1, 4096]. */
void android_glsl_compute_pass_size(const AndroidGlslPassDesc *pass,
    int input_w, int input_h, int viewport_w, int viewport_h, bool is_last,
    int *out_w, int *out_h);

/* Build the GLES2 shader source for one stage from a libretro .glsl file's
 * text: strips #version and #pragma lines, prepends VERTEX/FRAGMENT and
 * PARAMETER_UNIFORM defines, a precision block, and guarded COMPAT_*
 * defines. Caller frees. Returns NULL on allocation failure. */
char *android_glsl_build_shader_source(const char *source, bool is_vertex);

/* Read a shader file, expanding #include "..." lines relative to the
 * including file (depth-capped). Caller frees; NULL when unreadable.
 * When error is non-NULL it receives a short reason. */
char *android_glsl_read_shader_file(const char *path, char *error,
    int error_size);

/* ── Runtime (emulation thread only) ─────────────────────────────────── */

/* Request a shader selection. Kind none/sharp deactivates preset rendering
 * (the last good preset stays compiled for a quick switch back). Kind
 * bundled/user marks the preset at path for loading at the next present,
 * when the GL context is known current. A failed load keeps the previous
 * working preset rendering and records the failure for diagnostics. */
void android_glsl_request_shader(const char *path, const char *name, int kind);

/* Explicit user parameter value, by id. Applies to the loaded preset and
 * is remembered across preset switches (and applied at load, including
 * for warp/curvature ids). Unknown ids are remembered too, so the UI may
 * send values before the preset finishes loading. */
void android_glsl_set_param(const char *id, float value);

/* Forget explicit user values; loaded preset returns to defaults
 * (curvature forced back to 0). */
void android_glsl_reset_params(void);

/* Current value of a parameter: explicit user value, else loaded preset
 * value. Returns false when neither knows the id. */
bool android_glsl_param_value(const char *id, float *out);

/* True when a preset is loaded, selected, and expected to render. */
bool android_glsl_is_active(void);

/* True when the currently selected preset is the one actually loaded and
 * rendering (false while a load is pending, after a failed switch that
 * kept the previous shader, or after a render failure). The host uses
 * this to pick its fallback: a failed Sharp preset falls back to the
 * clean-room prescale rather than the previous shader. */
bool android_glsl_selected_preset_rendering(void);

/* True when a requested preset has not been attempted yet (it loads at
 * the next present, when the GL context is current). */
bool android_glsl_load_pending(void);

/* Convert the locked SDL texture pixels (ARGB8888, alpha byte ignored) to
 * the runtime's RGBA staging buffer. Call before SDL_UnlockTexture. */
void android_glsl_stage_source(const uint8_t *argb_pixels, int pitch,
    int width, int height);

/* Load any pending preset and render the staged source into the present
 * rect (x/y from the top-left of an output_w x output_h drawable; the GL
 * y-flip is handled here). The caller must have flushed SDL's renderer
 * queue first so the GL context is current and prior SDL work is done.
 * Returns true when the frame was presented by the preset; false means
 * the caller must fall back to its normal blit (diagnostics say why).
 * All GL state SDL_Renderer relies on is restored before returning. */
bool android_glsl_render(int output_w, int output_h,
    int rect_x, int rect_y, int rect_w, int rect_h);

/* Multi-line diagnostics for the loaded/selected shader: name, kind,
 * pass sizes/filters/wrap, every parameter id=value, compile status,
 * fallback state and reason. Returns bytes written (excluding NUL). */
int android_glsl_diagnostics(char *buf, int buf_size);

/* Parameter list of the loaded preset (the runtime is the source of
 * truth for ids/labels/ranges). Any out pointer may be NULL. */
int android_glsl_param_count(void);
bool android_glsl_param_info(int index, char *id, int id_size,
    char *label, int label_size, float *default_value, float *min_value,
    float *max_value, float *step, float *value);

/* Release GL objects. Emulation thread, context current. */
void android_glsl_shutdown(void);
