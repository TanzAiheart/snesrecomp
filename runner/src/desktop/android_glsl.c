/* Android GLES2 libretro GLSL preset runtime. See android_glsl.h.
 *
 * Clean-room implementation of the documented .glslp preset format and
 * the libretro GLSL shader conventions (VERTEX/FRAGMENT stages in one
 * file, VertexCoord/TexCoord attributes, Texture/InputSize/TextureSize/
 * OutputSize/FrameCount uniforms, Orig/Prev/Pass/PassPrev texture
 * prefixes, #pragma parameter). No shader files are bundled here; the
 * game supplies preset paths at runtime.
 *
 * GLES2 notes: framebuffers are RGBA8 (float/srgb requests fall back with
 * a diagnostics note), clamp_to_border becomes clamp_to_edge, and
 * non-power-of-two textures are forced to clamp_to_edge without mipmaps
 * because GLES2 would otherwise sample them as incomplete (black).
 */
#include "android_glsl.h"

#include <ctype.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(__ANDROID__) || defined(ANDROID_GLSL_ENABLE_GL)
#define ANDROID_GLSL_HAVE_GL 1
#include <GLES2/gl2.h>
#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_THREAD_LOCALS
#define STBI_ONLY_PNG
#define STBI_MAX_DIMENSIONS 4096
#define STBI_NO_FAILURE_STRINGS
#include "stb/stb_image.h"
#else
#define ANDROID_GLSL_HAVE_GL 0
#endif

/* ── Small helpers ───────────────────────────────────────────────────── */

static void copy_str(char *dst, int dst_size, const char *src) {
  if (dst_size <= 0) return;
  if (!src) src = "";
  snprintf(dst, (size_t)dst_size, "%s", src);
}

static bool str_eq_ci(const char *a, const char *b) {
  while (*a && *b) {
    if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
      return false;
    a++; b++;
  }
  return *a == *b;
}

static bool str_contains_ci(const char *haystack, const char *needle) {
  size_t n = strlen(needle);
  if (n == 0) return true;
  for (const char *p = haystack; *p; p++) {
    size_t i = 0;
    while (i < n && p[i] &&
           tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i]))
      i++;
    if (i == n) return true;
  }
  return false;
}

static void preset_note(AndroidGlslPreset *preset, const char *fmt, ...) {
  /* Append one short note line, truncating rather than overflowing. */
  char line[256];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(line, sizeof line, fmt, ap);
  va_end(ap);
  size_t used = strlen(preset->notes);
  if (used + 2 >= sizeof preset->notes) return;
  snprintf(preset->notes + used, sizeof preset->notes - used, "%s%s",
           used ? "; " : "", line);
}

static char *read_whole_file(const char *path, long *out_size) {
  FILE *f = fopen(path, "rb");
  if (!f) return NULL;
  if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
  long size = ftell(f);
  if (size < 0 || size > 16 * 1024 * 1024) { fclose(f); return NULL; }
  if (fseek(f, 0, SEEK_SET) != 0) { fclose(f); return NULL; }
  char *data = (char *)malloc((size_t)size + 1);
  if (!data) { fclose(f); return NULL; }
  if (size > 0 && fread(data, 1, (size_t)size, f) != (size_t)size) {
    free(data); fclose(f); return NULL;
  }
  fclose(f);
  data[size] = 0;
  if (out_size) *out_size = size;
  return data;
}

/* Join dir-of(base_path) + rel into dst; absolute rel wins. */
static void resolve_relative(char *dst, int dst_size, const char *base_path,
                             const char *rel) {
  if (!rel) rel = "";
  if (rel[0] == '/' || !base_path || !base_path[0]) {
    copy_str(dst, dst_size, rel);
    return;
  }
  const char *slash = strrchr(base_path, '/');
  if (!slash) { copy_str(dst, dst_size, rel); return; }
  snprintf(dst, (size_t)dst_size, "%.*s/%s",
           (int)(slash - base_path), base_path, rel);
}

static char *trim(char *s) {
  while (*s && isspace((unsigned char)*s)) s++;
  char *end = s + strlen(s);
  while (end > s && isspace((unsigned char)end[-1])) *--end = 0;
  return s;
}

static bool parse_bool(const char *s, bool fallback) {
  if (str_eq_ci(s, "true") || str_eq_ci(s, "1") || str_eq_ci(s, "yes"))
    return true;
  if (str_eq_ci(s, "false") || str_eq_ci(s, "0") || str_eq_ci(s, "no"))
    return false;
  return fallback;
}

static bool parse_float_full(const char *s, float *out) {
  if (!s || !*s) return false;
  char *end = NULL;
  double v = strtod(s, &end);
  if (end == s) return false;
  while (end && *end && isspace((unsigned char)*end)) end++;
  if (end && *end) return false;
  *out = (float)v;
  return true;
}

/* ── Preset parsing ──────────────────────────────────────────────────── */

typedef struct KeyValue {
  char key[128];
  char value[1024];
  int used;
} KeyValue;

static AndroidGlslParamDesc *preset_get_param(AndroidGlslPreset *preset,
                                              const char *id) {
  AndroidGlslParamDesc *p = android_glsl_preset_find_param(preset, id);
  if (p) return p;
  if (preset->n_params >= kAndroidGlslMaxParams) {
    preset_note(preset, "parameter '%s' dropped (over %d)", id,
                kAndroidGlslMaxParams);
    return NULL;
  }
  p = &preset->params[preset->n_params++];
  memset(p, 0, sizeof *p);
  copy_str(p->id, sizeof p->id, id);
  return p;
}

AndroidGlslParamDesc *android_glsl_preset_find_param(
    AndroidGlslPreset *preset, const char *id) {
  if (!preset || !id) return NULL;
  for (int i = 0; i < preset->n_params; i++)
    if (strcmp(preset->params[i].id, id) == 0) return &preset->params[i];
  return NULL;
}

static int parse_scale_type(const char *s) {
  if (str_eq_ci(s, "source")) return kAndroidGlslScaleSource;
  if (str_eq_ci(s, "viewport")) return kAndroidGlslScaleViewport;
  if (str_eq_ci(s, "absolute")) return kAndroidGlslScaleAbsolute;
  return kAndroidGlslScaleNone;
}

static int parse_wrap_mode(AndroidGlslPreset *preset, const char *s,
                           const char *what) {
  if (str_eq_ci(s, "repeat")) return kAndroidGlslWrapRepeat;
  if (str_eq_ci(s, "mirrored_repeat")) return kAndroidGlslWrapMirroredRepeat;
  if (str_eq_ci(s, "clamp_to_border") || str_eq_ci(s, "clamp")) {
    preset_note(preset, "%s wrap %s -> clamp_to_edge (no GLES2 border)",
                what, s);
    return kAndroidGlslWrapClampToEdge;
  }
  return kAndroidGlslWrapClampToEdge; /* clamp_to_edge and anything else */
}

/* Match "<prefix><digits>" exactly; returns pass index or -1. */
static int match_pass_key(const char *key, const char *prefix, int n_pass) {
  size_t n = strlen(prefix);
  if (strncmp(key, prefix, n) != 0) return -1;
  const char *digits = key + n;
  if (!isdigit((unsigned char)*digits)) return -1;
  char *end = NULL;
  long idx = strtol(digits, &end, 10);
  if (!end || *end) return -1;
  if (idx < 0 || idx >= n_pass) return -2; /* well-formed but out of range */
  return (int)idx;
}

static void split_id_list(AndroidGlslPreset *preset, char *value,
                          bool is_textures) {
  char *cursor = value;
  while (cursor && *cursor) {
    char *semi = strchr(cursor, ';');
    if (semi) *semi = 0;
    char *id = trim(cursor);
    if (*id) {
      if (is_textures) {
        bool exists = false;
        for (int i = 0; i < preset->n_textures; i++)
          if (strcmp(preset->textures[i].id, id) == 0) exists = true;
        if (!exists) {
          if (preset->n_textures >= kAndroidGlslMaxTextures) {
            preset_note(preset, "texture '%s' dropped (over %d)", id,
                        kAndroidGlslMaxTextures);
          } else {
            AndroidGlslTextureDesc *t =
                &preset->textures[preset->n_textures++];
            memset(t, 0, sizeof *t);
            copy_str(t->id, sizeof t->id, id);
            t->wrap_mode = kAndroidGlslWrapClampToEdge;
          }
        }
      } else {
        preset_get_param(preset, id);
      }
    }
    cursor = semi ? semi + 1 : NULL;
  }
}

bool android_glsl_parse_preset_file(const char *path, AndroidGlslPreset *out) {
  if (!out) return false;
  memset(out, 0, sizeof *out);
  out->feedback_pass = -1;
  if (!path || !path[0]) {
    copy_str(out->error, sizeof out->error, "empty preset path");
    return false;
  }
  copy_str(out->preset_path, sizeof out->preset_path, path);

  /* A single .glsl file is a one-pass preset. */
  size_t path_len = strlen(path);
  if (path_len >= 5 && str_eq_ci(path + path_len - 5, ".glsl")) {
    out->n_pass = 1;
    AndroidGlslPassDesc *pass = &out->passes[0];
    pass->filter_linear = -1;
    pass->scale_x = pass->scale_y = 1.0f;
    pass->wrap_mode = kAndroidGlslWrapClampToEdge;
    copy_str(pass->shader_rel, sizeof pass->shader_rel, path);
    copy_str(pass->shader_path, sizeof pass->shader_path, path);
    return true;
  }

  char *data = read_whole_file(path, NULL);
  if (!data) {
    snprintf(out->error, sizeof out->error, "cannot read preset '%s'", path);
    return false;
  }

  /* Collect key=value pairs first so key order in the file does not
   * matter (parameter overrides may precede the parameters list). */
  int cap = 64, n_kv = 0;
  KeyValue *kvs = (KeyValue *)calloc((size_t)cap, sizeof(KeyValue));
  if (!kvs) { free(data); copy_str(out->error, sizeof out->error, "out of memory"); return false; }
  char *cursor = data;
  while (cursor && *cursor) {
    char *line_end = strchr(cursor, '\n');
    if (line_end) *line_end = 0;
    char *line = trim(cursor);
    cursor = line_end ? line_end + 1 : NULL;
    if (!*line || line[0] == '#' ||
        (line[0] == '/' && line[1] == '/'))
      continue;
    char *eq = strchr(line, '=');
    if (!eq) {
      preset_note(out, "ignored line without '=': %.40s", line);
      continue;
    }
    *eq = 0;
    char *key = trim(line);
    char *value = trim(eq + 1);
    size_t vlen = strlen(value);
    if (vlen >= 2 && value[0] == '"' && value[vlen - 1] == '"') {
      value[vlen - 1] = 0;
      value++;
    }
    if (n_kv == cap) {
      cap *= 2;
      KeyValue *grown = (KeyValue *)realloc(kvs, (size_t)cap * sizeof(KeyValue));
      if (!grown) break;
      kvs = grown;
    }
    copy_str(kvs[n_kv].key, sizeof kvs[n_kv].key, key);
    copy_str(kvs[n_kv].value, sizeof kvs[n_kv].value, value);
    kvs[n_kv].used = 0;
    n_kv++;
  }
  free(data);

  /* shaders=N first: everything else is indexed by pass. */
  for (int i = 0; i < n_kv; i++) {
    if (strcmp(kvs[i].key, "shaders") == 0) {
      out->n_pass = atoi(kvs[i].value);
      kvs[i].used = 1;
    }
  }
  if (out->n_pass < 1 || out->n_pass > kAndroidGlslMaxPasses) {
    snprintf(out->error, sizeof out->error,
             "preset '%s': shaders=%d missing or out of range 1..%d",
             path, out->n_pass, kAndroidGlslMaxPasses);
    free(kvs);
    return false;
  }
  for (int i = 0; i < out->n_pass; i++) {
    AndroidGlslPassDesc *pass = &out->passes[i];
    pass->filter_linear = -1;
    pass->scale_x = pass->scale_y = 1.0f;
    /* libretro default wrap is clamp_to_border; GLES2 maps it to edge. */
    pass->wrap_mode = kAndroidGlslWrapClampToEdge;
  }

  static const struct { const char *prefix; int field; } kPassKeys[] = {
    /* Longest prefixes first so scale_type_x wins over scale_type. */
    {"scale_type_x", 1}, {"scale_type_y", 2}, {"scale_type", 3},
    {"filter_linear", 4}, {"float_framebuffer", 5},
    {"srgb_framebuffer", 6}, {"mipmap_input", 7}, {"frame_count_mod", 8},
    {"wrap_mode", 9}, {"scale_x", 10}, {"scale_y", 11}, {"scale", 12},
    {"shader", 13}, {"alias", 14},
  };
  for (int i = 0; i < n_kv; i++) {
    if (kvs[i].used) continue;
    const char *key = kvs[i].key, *value = kvs[i].value;
    bool handled = false;
    for (size_t k = 0; k < sizeof kPassKeys / sizeof kPassKeys[0] && !handled; k++) {
      int idx = match_pass_key(key, kPassKeys[k].prefix, out->n_pass);
      if (idx == -1) continue;
      handled = true;
      kvs[i].used = 1;
      if (idx == -2) {
        preset_note(out, "key '%s' pass index out of range", key);
        break;
      }
      AndroidGlslPassDesc *pass = &out->passes[idx];
      float f = 0;
      switch (kPassKeys[k].field) {
        case 1: pass->scale_type_x = parse_scale_type(value); break;
        case 2: pass->scale_type_y = parse_scale_type(value); break;
        case 3: pass->scale_type_x = pass->scale_type_y =
                    parse_scale_type(value); break;
        case 4: pass->filter_linear = parse_bool(value, false) ? 1 : 0; break;
        case 5: pass->float_framebuffer = parse_bool(value, false); break;
        case 6: pass->srgb_framebuffer = parse_bool(value, false); break;
        case 7: pass->mipmap_input = parse_bool(value, false); break;
        case 8: pass->frame_count_mod = atoi(value); break;
        case 9: {
          char what[32];
          snprintf(what, sizeof what, "pass %d", idx);
          pass->wrap_mode = parse_wrap_mode(out, value, what);
          break;
        }
        case 10: if (parse_float_full(value, &f)) pass->scale_x = f; break;
        case 11: if (parse_float_full(value, &f)) pass->scale_y = f; break;
        case 12:
          if (parse_float_full(value, &f)) pass->scale_x = pass->scale_y = f;
          break;
        case 13: copy_str(pass->shader_rel, sizeof pass->shader_rel, value); break;
        case 14: copy_str(pass->alias, sizeof pass->alias, value); break;
      }
    }
    if (handled) continue;
    if (strcmp(key, "textures") == 0) {
      char buf[1024];
      copy_str(buf, sizeof buf, value);
      split_id_list(out, buf, true);
      kvs[i].used = 1;
    } else if (strcmp(key, "parameters") == 0) {
      char buf[1024];
      copy_str(buf, sizeof buf, value);
      split_id_list(out, buf, false);
      kvs[i].used = 1;
    } else if (strcmp(key, "feedback_pass") == 0) {
      out->feedback_pass = atoi(value);
      kvs[i].used = 1;
      preset_note(out,
          "feedback_pass=%d: previous-frame pass output is available as "
          "PassPrev%d (no separate feedback binding)", out->feedback_pass,
          out->feedback_pass);
    }
  }

  /* Remaining keys: texture properties, then parameter overrides. */
  for (int i = 0; i < n_kv; i++) {
    if (kvs[i].used) continue;
    const char *key = kvs[i].key, *value = kvs[i].value;
    bool handled = false;
    for (int t = 0; t < out->n_textures && !handled; t++) {
      AndroidGlslTextureDesc *tex = &out->textures[t];
      size_t id_len = strlen(tex->id);
      if (strncmp(key, tex->id, id_len) != 0) continue;
      const char *suffix = key + id_len;
      if (!*suffix) {
        copy_str(tex->path_rel, sizeof tex->path_rel, value);
        handled = true;
      } else if (strcmp(suffix, "_linear") == 0) {
        tex->linear = parse_bool(value, false);
        handled = true;
      } else if (strcmp(suffix, "_mipmap") == 0) {
        tex->mipmap = parse_bool(value, false);
        handled = true;
      } else if (strcmp(suffix, "_wrap_mode") == 0) {
        char what[80];
        snprintf(what, sizeof what, "texture %s", tex->id);
        tex->wrap_mode = parse_wrap_mode(out, value, what);
        handled = true;
      }
    }
    if (handled) { kvs[i].used = 1; continue; }
    float f;
    if (parse_float_full(value, &f)) {
      AndroidGlslParamDesc *p = preset_get_param(out, key);
      if (p) {
        p->has_preset_value = 1;
        p->preset_value = f;
      }
      kvs[i].used = 1;
    } else {
      preset_note(out, "unknown preset key '%s' ignored", key);
      kvs[i].used = 1;
    }
  }
  free(kvs);

  for (int i = 0; i < out->n_pass; i++) {
    AndroidGlslPassDesc *pass = &out->passes[i];
    if (!pass->shader_rel[0]) {
      snprintf(out->error, sizeof out->error,
               "preset '%s': shader%d missing", path, i);
      return false;
    }
    resolve_relative(pass->shader_path, sizeof pass->shader_path, path,
                     pass->shader_rel);
    if (pass->float_framebuffer)
      preset_note(out, "pass %d float_framebuffer -> RGBA8 (GLES2)", i);
    if (pass->srgb_framebuffer)
      preset_note(out, "pass %d srgb_framebuffer -> RGBA8 (GLES2)", i);
  }
  for (int i = 0; i < out->n_textures; i++) {
    AndroidGlslTextureDesc *tex = &out->textures[i];
    if (!tex->path_rel[0])
      preset_note(out, "texture '%s' has no path; bound as 1x1 black",
                  tex->id);
    resolve_relative(tex->path, sizeof tex->path, path, tex->path_rel);
  }
  return true;
}

/* ── #pragma parameter ───────────────────────────────────────────────── */

/* Next token: quoted string (contents) or whitespace-delimited word.
 * Advances *cursor past it. Returns false at end of line. */
static bool next_token(const char **cursor, char *out, int out_size) {
  const char *p = *cursor;
  while (*p && isspace((unsigned char)*p)) p++;
  if (!*p) { *cursor = p; return false; }
  int n = 0;
  if (*p == '"') {
    p++;
    while (*p && *p != '"') {
      if (n < out_size - 1) out[n++] = *p;
      p++;
    }
    if (*p == '"') p++;
  } else {
    while (*p && !isspace((unsigned char)*p)) {
      if (n < out_size - 1) out[n++] = *p;
      p++;
    }
  }
  out[n] = 0;
  *cursor = p;
  return true;
}

void android_glsl_parse_pragma_params(const char *source,
                                      AndroidGlslPreset *preset) {
  if (!source || !preset) return;
  const char *cursor = source;
  while (*cursor) {
    const char *line_end = strchr(cursor, '\n');
    int line_len = line_end ? (int)(line_end - cursor) : (int)strlen(cursor);
    char line[512];
    if (line_len >= (int)sizeof line) line_len = (int)sizeof line - 1;
    memcpy(line, cursor, (size_t)line_len);
    line[line_len] = 0;
    cursor = line_end ? line_end + 1 : cursor + strlen(cursor);

    const char *p = line;
    while (*p && isspace((unsigned char)*p)) p++;
    if (strncmp(p, "#pragma", 7) != 0) continue;
    p += 7;
    char word[64];
    if (!next_token(&p, word, sizeof word)) continue;
    if (strcmp(word, "parameter") != 0) continue;
    char id[64], label[128], tok[64];
    if (!next_token(&p, id, sizeof id)) continue;
    label[0] = 0;
    float def = 0, min_v = 0, max_v = 1, step = 0;
    /* Label is quoted in well-formed shaders; tolerate its absence by
     * checking whether the next token parses as a number. */
    const char *save = p;
    if (next_token(&p, label, sizeof label)) {
      float probe;
      if (parse_float_full(label, &probe)) {
        def = probe;
        label[0] = 0;
      } else if (next_token(&p, tok, sizeof tok)) {
        parse_float_full(tok, &def);
      }
    } else {
      p = save;
    }
    if (next_token(&p, tok, sizeof tok)) parse_float_full(tok, &min_v);
    if (next_token(&p, tok, sizeof tok)) parse_float_full(tok, &max_v);
    if (next_token(&p, tok, sizeof tok)) parse_float_full(tok, &step);
    if (step <= 0) step = (max_v > min_v) ? (max_v - min_v) / 100.0f : 0.01f;

    AndroidGlslParamDesc *param = preset_get_param(preset, id);
    if (!param || param->has_pragma) continue; /* first definition wins */
    param->has_pragma = 1;
    copy_str(param->label, sizeof param->label, label[0] ? label : id);
    param->default_value = def;
    param->min_value = min_v;
    param->max_value = max_v;
    param->step = step;
  }
}

static bool is_curvature_id(const char *id) {
  return str_contains_ci(id, "warp") || str_contains_ci(id, "curvature");
}

void android_glsl_preset_apply_defaults(AndroidGlslPreset *preset,
    const char *const *explicit_ids, const float *explicit_values,
    int n_explicit) {
  if (!preset) return;
  for (int i = 0; i < preset->n_params; i++) {
    AndroidGlslParamDesc *p = &preset->params[i];
    if (!p->has_pragma && p->has_preset_value) {
      /* Override without a #pragma: no known range, default = override. */
      p->default_value = p->preset_value;
      p->min_value = p->max_value = p->preset_value;
      p->step = 0.01f;
      copy_str(p->label, sizeof p->label, p->id);
    }
    float v = p->has_preset_value ? p->preset_value : p->default_value;
    if (p->has_pragma && p->max_value > p->min_value) {
      if (v < p->min_value) v = p->min_value;
      if (v > p->max_value) v = p->max_value;
    }
    p->curvature_forced = 0;
    if (is_curvature_id(p->id) && v != 0.0f) {
      /* Curvature/warp starts off; only an explicit user value (below)
       * may turn it on. Applied after clamping on purpose: some shaders
       * declare a range that excludes 0. */
      v = 0.0f;
      p->curvature_forced = 1;
    } else if (is_curvature_id(p->id)) {
      p->curvature_forced = 1; /* still report the policy in diagnostics */
    }
    p->explicit_user = 0;
    for (int e = 0; e < n_explicit; e++) {
      if (explicit_ids && explicit_values &&
          strcmp(explicit_ids[e], p->id) == 0) {
        v = explicit_values[e];
        if (p->has_pragma && p->max_value > p->min_value) {
          if (v < p->min_value) v = p->min_value;
          if (v > p->max_value) v = p->max_value;
        }
        p->explicit_user = 1;
        p->curvature_forced = 0;
      }
    }
    p->value = v;
  }
}

/* ── Scale math ──────────────────────────────────────────────────────── */

static int clamp_dim(float v) {
  if (!(v > 0.0f)) return 1; /* also catches NaN */
  if (v > 4096.0f) return 4096;
  int iv = (int)(v + 0.5f);
  return iv < 1 ? 1 : iv;
}

static int scale_axis(int type, float scale, int input, int viewport,
                      bool is_last) {
  switch (type) {
    case kAndroidGlslScaleAbsolute: return clamp_dim(scale);
    case kAndroidGlslScaleSource: return clamp_dim(input * scale);
    case kAndroidGlslScaleViewport: return clamp_dim(viewport * scale);
    default:
      return is_last ? clamp_dim((float)viewport)
                     : clamp_dim(input * scale);
  }
}

void android_glsl_compute_pass_size(const AndroidGlslPassDesc *pass,
    int input_w, int input_h, int viewport_w, int viewport_h, bool is_last,
    int *out_w, int *out_h) {
  if (is_last) {
    /* Final pass always lands in the present rect. */
    *out_w = clamp_dim((float)viewport_w);
    *out_h = clamp_dim((float)viewport_h);
    return;
  }
  *out_w = scale_axis(pass->scale_type_x, pass->scale_x, input_w,
                      viewport_w, false);
  *out_h = scale_axis(pass->scale_type_y, pass->scale_y, input_h,
                      viewport_h, false);
}

/* ── Shader source handling ──────────────────────────────────────────── */

typedef struct StrBuf {
  char *data;
  size_t size, cap;
  bool oom;
} StrBuf;

static void sb_append(StrBuf *sb, const char *text, size_t len) {
  if (sb->oom) return;
  if (sb->size + len + 1 > sb->cap) {
    size_t cap = sb->cap ? sb->cap * 2 : 4096;
    while (cap < sb->size + len + 1) cap *= 2;
    char *grown = (char *)realloc(sb->data, cap);
    if (!grown) { sb->oom = true; return; }
    sb->data = grown;
    sb->cap = cap;
  }
  memcpy(sb->data + sb->size, text, len);
  sb->size += len;
  sb->data[sb->size] = 0;
}

static void sb_append_str(StrBuf *sb, const char *text) {
  sb_append(sb, text, strlen(text));
}

static bool read_shader_recursive(const char *path, int depth, StrBuf *out,
                                  char *error, int error_size) {
  if (depth > 8) {
    if (error) snprintf(error, (size_t)error_size,
                        "#include nesting too deep at '%s'", path);
    return false;
  }
  char *data = read_whole_file(path, NULL);
  if (!data) {
    if (error) snprintf(error, (size_t)error_size,
                        "cannot read shader '%s'", path);
    return false;
  }
  const char *cursor = data;
  bool ok = true;
  while (*cursor && ok) {
    const char *line_end = strchr(cursor, '\n');
    int line_len = line_end ? (int)(line_end - cursor) : (int)strlen(cursor);
    const char *p = cursor;
    while (p < cursor + line_len && isspace((unsigned char)*p)) p++;
    if (line_len - (int)(p - cursor) >= 8 && strncmp(p, "#include", 8) == 0) {
      char line[1024];
      int copy = line_len < (int)sizeof line - 1 ? line_len
                                                 : (int)sizeof line - 1;
      memcpy(line, cursor, (size_t)copy);
      line[copy] = 0;
      const char *q = strchr(line, '"');
      char inc[512] = "";
      if (q) {
        const char *q2 = strchr(q + 1, '"');
        if (q2) {
          int n = (int)(q2 - q - 1);
          if (n >= (int)sizeof inc) n = (int)sizeof inc - 1;
          memcpy(inc, q + 1, (size_t)n);
          inc[n] = 0;
        }
      }
      if (!inc[0]) {
        if (error) snprintf(error, (size_t)error_size,
                            "malformed #include in '%s'", path);
        ok = false;
        break;
      }
      char resolved[1024];
      resolve_relative(resolved, sizeof resolved, path, inc);
      ok = read_shader_recursive(resolved, depth + 1, out, error,
                                 error_size);
    } else {
      sb_append(out, cursor, (size_t)line_len);
      sb_append_str(out, "\n");
    }
    cursor = line_end ? line_end + 1 : cursor + strlen(cursor);
  }
  free(data);
  if (out->oom) {
    if (error) snprintf(error, (size_t)error_size, "out of memory");
    return false;
  }
  return ok;
}

char *android_glsl_read_shader_file(const char *path, char *error,
                                    int error_size) {
  StrBuf sb = {0};
  if (!read_shader_recursive(path, 0, &sb, error, error_size)) {
    free(sb.data);
    return NULL;
  }
  if (!sb.data) sb_append_str(&sb, "");
  return sb.data;
}

char *android_glsl_build_shader_source(const char *source, bool is_vertex) {
  if (!source) return NULL;
  StrBuf sb = {0};
  sb_append_str(&sb, is_vertex ? "#define VERTEX\n" : "#define FRAGMENT\n");
  sb_append_str(&sb, "#define PARAMETER_UNIFORM\n");
  if (!is_vertex) {
    sb_append_str(&sb,
        "#ifdef GL_FRAGMENT_PRECISION_HIGH\n"
        "precision highp float;\n"
        "#else\n"
        "precision mediump float;\n"
        "#endif\n");
  }
  /* COMPAT_* fallback defines (libretro slang-to-GLSL vocabulary),
   * emitted only for macros the shader does not define itself.
   * Official libretro GLSL headers define these unconditionally
   * (e.g. COMPAT_PRECISION mediump in the vertex section), and a
   * preamble define with a different body is a hard preprocessor
   * error on strict drivers (Mesa: "Redefinition of macro
   * COMPAT_PRECISION", hit by sharp-shimmerless + crt-easymode),
   * so the shader's own header must win by omission, not guards. */
  static const struct { const char *macro, *fallback; } compat[] = {
      {"COMPAT_TEXTURE",
       "#define COMPAT_TEXTURE texture2D\n"},
      {"COMPAT_TEXTURE2D",
       "#define COMPAT_TEXTURE2D texture2D\n"},
      {"COMPAT_VARYING",
       "#define COMPAT_VARYING varying\n"},
      {"COMPAT_ATTRIBUTE",
       "#define COMPAT_ATTRIBUTE attribute\n"},
  };
  for (size_t i = 0; i < sizeof(compat) / sizeof(compat[0]); i++) {
    char needle[64];
    snprintf(needle, sizeof(needle), "#define %s", compat[i].macro);
    if (!strstr(source, needle)) sb_append_str(&sb, compat[i].fallback);
  }
  if (!strstr(source, "#define COMPAT_PRECISION"))
    sb_append_str(&sb, is_vertex
        ? "#define COMPAT_PRECISION highp\n"
        : "#define COMPAT_PRECISION mediump\n");

  const char *cursor = source;
  while (*cursor) {
    const char *line_end = strchr(cursor, '\n');
    int line_len = line_end ? (int)(line_end - cursor) : (int)strlen(cursor);
    const char *p = cursor;
    while (p < cursor + line_len && isspace((unsigned char)*p)) p++;
    int rest = line_len - (int)(p - cursor);
    bool strip =
        (rest >= 8 && strncmp(p, "#version", 8) == 0) ||
        (rest >= 7 && strncmp(p, "#pragma", 7) == 0) ||
        (rest >= 8 && strncmp(p, "#include", 8) == 0);
    if (!strip) {
      sb_append(&sb, cursor, (size_t)line_len);
      sb_append_str(&sb, "\n");
    }
    cursor = line_end ? line_end + 1 : cursor + strlen(cursor);
  }
  if (sb.oom) { free(sb.data); return NULL; }
  if (!sb.data) sb_append_str(&sb, "");
  return sb.data;
}

/* ── Runtime state (emulation thread only) ───────────────────────────── */

#define ANDROID_GLSL_MAX_EXPLICIT 64

typedef struct ExplicitParam {
  char id[64];
  float value;
} ExplicitParam;

static ExplicitParam g_explicit[ANDROID_GLSL_MAX_EXPLICIT];
static int g_n_explicit;

static int g_requested_kind = kAndroidShaderNone;
static char g_requested_path[1024];
static char g_requested_name[256];
static bool g_load_pending;      /* requested preset not yet attempted */
static char g_last_error[1024];  /* last load/render failure */
static char g_failed_attempt[512]; /* "name (path): reason" of last failure */
static bool g_render_failed;     /* FBO/render failure; retry on resize */
static int g_render_failed_w, g_render_failed_h;

static uint8_t *g_stage_rgba;
static int g_stage_w, g_stage_h;
static size_t g_stage_cap;

#if ANDROID_GLSL_HAVE_GL

typedef struct TexUniformLoc {
  GLint texture, input_size, texture_size, texcoord_attrib;
  GLenum input_size_type, texture_size_type;
} TexUniformLoc;

typedef struct RuntimePass {
  GLuint program;
  GLuint fbo;
  GLuint tex[2];       /* double-buffered output (PassPrev = other) */
  int cur;             /* index rendered into this frame */
  int width, height;   /* current output size, 0 = unallocated */
  char compile_status[160];
  GLint mvp, output_size, frame_count, frame_direction;
  GLenum output_size_type, frame_count_type, frame_direction_type;
  GLint vertex_coord, lut_texcoord;
  TexUniformLoc top, orig, prev[7];
  TexUniformLoc pass[kAndroidGlslMaxPasses];
  TexUniformLoc pass_prev[kAndroidGlslMaxPasses];
  TexUniformLoc alias[kAndroidGlslMaxPasses]; /* by aliased pass index */
  GLint lut[kAndroidGlslMaxTextures];
  GLint param_loc[kAndroidGlslMaxParams];
  int last_out_w, last_out_h; /* for diagnostics */
} RuntimePass;

typedef struct RuntimeShader {
  AndroidGlslPreset preset;
  char name[256];
  char path[1024];
  int kind;
  RuntimePass passes[kAndroidGlslMaxPasses];
  GLuint lut_tex[kAndroidGlslMaxTextures];
  int lut_w[kAndroidGlslMaxTextures], lut_h[kAndroidGlslMaxTextures];
  GLuint input_ring[8]; /* rotating input textures; Prev = older slots */
  int input_w, input_h;
  unsigned frame_count;
  bool npot_note_done;
} RuntimeShader;

static RuntimeShader *g_shader; /* last successfully loaded preset */

static void runtime_destroy(RuntimeShader *rs) {
  if (!rs) return;
  for (int i = 0; i < rs->preset.n_pass; i++) {
    RuntimePass *p = &rs->passes[i];
    if (p->program) glDeleteProgram(p->program);
    if (p->fbo) glDeleteFramebuffers(1, &p->fbo);
    glDeleteTextures(2, p->tex);
  }
  for (int i = 0; i < rs->preset.n_textures; i++)
    if (rs->lut_tex[i]) glDeleteTextures(1, &rs->lut_tex[i]);
  glDeleteTextures(8, rs->input_ring);
  free(rs);
}

static GLenum wrap_gl(int wrap) {
  switch (wrap) {
    case kAndroidGlslWrapRepeat: return GL_REPEAT;
    case kAndroidGlslWrapMirroredRepeat: return GL_MIRRORED_REPEAT;
    default: return GL_CLAMP_TO_EDGE;
  }
}

static bool is_pot(int v) { return v > 0 && (v & (v - 1)) == 0; }

/* Set sampling state on the currently bound texture, applying the GLES2
 * NPOT restrictions (clamp + no mipmaps) when needed. Returns true when
 * a restriction had to be applied. */
static bool apply_sampling(int width, int height, bool linear, int wrap,
                           bool mipmap) {
  bool restricted = false;
  GLenum gl_wrap = wrap_gl(wrap);
  GLenum mag = linear ? GL_LINEAR : GL_NEAREST;
  GLenum min = mag;
  if (!is_pot(width) || !is_pot(height)) {
    if (gl_wrap != GL_CLAMP_TO_EDGE) restricted = true;
    if (mipmap) restricted = true;
    gl_wrap = GL_CLAMP_TO_EDGE;
    mipmap = false;
  }
  if (mipmap)
    min = linear ? GL_LINEAR_MIPMAP_LINEAR : GL_NEAREST_MIPMAP_NEAREST;
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, (GLint)gl_wrap);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, (GLint)gl_wrap);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, (GLint)mag);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, (GLint)min);
  return restricted;
}

static GLenum uniform_type(GLuint program, GLint location) {
  if (location < 0) return 0;
  GLint count = 0;
  glGetProgramiv(program, GL_ACTIVE_UNIFORMS, &count);
  char name[128];
  for (GLint i = 0; i < count; i++) {
    GLsizei len = 0;
    GLint size = 0;
    GLenum type = 0;
    glGetActiveUniform(program, (GLuint)i, sizeof name, &len, &size, &type,
                       name);
    if (glGetUniformLocation(program, name) == location) return type;
  }
  return 0;
}

static void read_tex_uniform(GLuint program, const char *prefix,
                             TexUniformLoc *out) {
  char buf[160];
  snprintf(buf, sizeof buf, "%sTexture", prefix);
  out->texture = glGetUniformLocation(program, buf);
  snprintf(buf, sizeof buf, "%sInputSize", prefix);
  out->input_size = glGetUniformLocation(program, buf);
  out->input_size_type = uniform_type(program, out->input_size);
  snprintf(buf, sizeof buf, "%sTextureSize", prefix);
  out->texture_size = glGetUniformLocation(program, buf);
  out->texture_size_type = uniform_type(program, out->texture_size);
  snprintf(buf, sizeof buf, "%sTexCoord", prefix);
  out->texcoord_attrib = glGetAttribLocation(program, buf);
}

static bool compile_stage(GLuint program, GLenum type, const char *source,
                          char *log, int log_size) {
  GLuint shader = glCreateShader(type);
  if (!shader) {
    snprintf(log, (size_t)log_size, "glCreateShader failed");
    return false;
  }
  const GLchar *strings[1] = { source };
  GLint lengths[1] = { (GLint)strlen(source) };
  glShaderSource(shader, 1, strings, lengths);
  glCompileShader(shader);
  GLint status = GL_FALSE;
  glGetShaderiv(shader, GL_COMPILE_STATUS, &status);
  log[0] = 0;
  glGetShaderInfoLog(shader, log_size, NULL, log);
  if (status == GL_TRUE) glAttachShader(program, shader);
  glDeleteShader(shader);
  return status == GL_TRUE;
}

static void collect_uniforms(RuntimeShader *rs, int pass_index) {
  RuntimePass *p = &rs->passes[pass_index];
  GLuint program = p->program;
  p->mvp = glGetUniformLocation(program, "MVPMatrix");
  p->output_size = glGetUniformLocation(program, "OutputSize");
  p->output_size_type = uniform_type(program, p->output_size);
  p->frame_count = glGetUniformLocation(program, "FrameCount");
  p->frame_count_type = uniform_type(program, p->frame_count);
  p->frame_direction = glGetUniformLocation(program, "FrameDirection");
  p->frame_direction_type = uniform_type(program, p->frame_direction);
  p->vertex_coord = glGetAttribLocation(program, "VertexCoord");
  p->lut_texcoord = glGetAttribLocation(program, "LUTTexCoord");
  read_tex_uniform(program, "", &p->top);
  read_tex_uniform(program, "Orig", &p->orig);
  char prefix[80];
  for (int i = 0; i < 7; i++) {
    if (i == 0) snprintf(prefix, sizeof prefix, "Prev");
    else snprintf(prefix, sizeof prefix, "Prev%d", i);
    read_tex_uniform(program, prefix, &p->prev[i]);
  }
  for (int i = 0; i < rs->preset.n_pass; i++) {
    snprintf(prefix, sizeof prefix, "Pass%d", i);
    read_tex_uniform(program, prefix, &p->pass[i]);
    snprintf(prefix, sizeof prefix, "PassPrev%d", i);
    read_tex_uniform(program, prefix, &p->pass_prev[i]);
    if (rs->preset.passes[i].alias[0])
      read_tex_uniform(program, rs->preset.passes[i].alias, &p->alias[i]);
    else {
      p->alias[i].texture = -1;
      p->alias[i].input_size = p->alias[i].texture_size = -1;
      p->alias[i].texcoord_attrib = -1;
    }
  }
  for (int i = 0; i < rs->preset.n_textures; i++)
    p->lut[i] = glGetUniformLocation(program, rs->preset.textures[i].id);
  for (int i = 0; i < rs->preset.n_params; i++)
    p->param_loc[i] =
        glGetUniformLocation(program, rs->preset.params[i].id);
}

/* Load + compile a preset into a fresh RuntimeShader. On failure returns
 * NULL and fills error; the caller keeps any previous shader. */
static RuntimeShader *runtime_load(const char *path, const char *name,
                                   int kind, char *error, int error_size) {
  RuntimeShader *rs = (RuntimeShader *)calloc(1, sizeof(RuntimeShader));
  if (!rs) {
    snprintf(error, (size_t)error_size, "out of memory");
    return NULL;
  }
  copy_str(rs->name, sizeof rs->name, name && name[0] ? name : path);
  copy_str(rs->path, sizeof rs->path, path);
  rs->kind = kind;
  if (!android_glsl_parse_preset_file(path, &rs->preset)) {
    snprintf(error, (size_t)error_size, "%s", rs->preset.error);
    free(rs);
    return NULL;
  }

  /* Read pass sources first: #pragma params from every pass (and its
   * includes) define the parameter list. */
  char *sources[kAndroidGlslMaxPasses] = {0};
  for (int i = 0; i < rs->preset.n_pass; i++) {
    char read_error[512] = "";
    sources[i] = android_glsl_read_shader_file(
        rs->preset.passes[i].shader_path, read_error, sizeof read_error);
    if (!sources[i]) {
      snprintf(error, (size_t)error_size, "pass %d: %s", i, read_error);
      goto fail;
    }
    android_glsl_parse_pragma_params(sources[i], &rs->preset);
  }
  {
    const char *ids[ANDROID_GLSL_MAX_EXPLICIT];
    float values[ANDROID_GLSL_MAX_EXPLICIT];
    for (int i = 0; i < g_n_explicit; i++) {
      ids[i] = g_explicit[i].id;
      values[i] = g_explicit[i].value;
    }
    android_glsl_preset_apply_defaults(&rs->preset, ids, values,
                                       g_n_explicit);
  }

  for (int i = 0; i < rs->preset.n_pass; i++) {
    RuntimePass *p = &rs->passes[i];
    char *vertex_src = android_glsl_build_shader_source(sources[i], true);
    char *fragment_src = android_glsl_build_shader_source(sources[i], false);
    p->program = glCreateProgram();
    char log[1024] = "";
    bool ok = vertex_src && fragment_src && p->program &&
              compile_stage(p->program, GL_VERTEX_SHADER, vertex_src,
                            log, sizeof log);
    if (ok) {
      char flog[1024] = "";
      ok = compile_stage(p->program, GL_FRAGMENT_SHADER, fragment_src,
                         flog, sizeof flog);
      if (!ok) copy_str(log, sizeof log, flog);
      else if (flog[0]) copy_str(log, sizeof log, flog);
    }
    free(vertex_src);
    free(fragment_src);
    if (!ok) {
      snprintf(error, (size_t)error_size, "pass %d (%s) compile: %.700s",
               i, rs->preset.passes[i].shader_rel,
               log[0] ? log : "unknown error");
      goto fail;
    }
    glLinkProgram(p->program);
    GLint linked = GL_FALSE;
    glGetProgramiv(p->program, GL_LINK_STATUS, &linked);
    char link_log[512] = "";
    glGetProgramInfoLog(p->program, sizeof link_log, NULL, link_log);
    if (linked != GL_TRUE) {
      snprintf(error, (size_t)error_size, "pass %d (%s) link: %.700s",
               i, rs->preset.passes[i].shader_rel,
               link_log[0] ? link_log : "unknown error");
      goto fail;
    }
    snprintf(p->compile_status, sizeof p->compile_status, "ok%s%.120s",
             log[0] ? " (warnings: " : "", log[0] ? log : "");
    if (log[0]) {
      size_t used = strlen(p->compile_status);
      if (used + 1 < sizeof p->compile_status)
        copy_str(p->compile_status + used,
                 (int)(sizeof p->compile_status - used), ")");
    }
    glGenFramebuffers(1, &p->fbo);
    glGenTextures(2, p->tex);
    collect_uniforms(rs, i);
  }

  /* LUT textures (PNG via the vendored stb_image). A missing/unreadable
   * file fails the preset so the fallback is visible, not a silent
   * black LUT; a texture with no path at all binds 1x1 black. */
  for (int i = 0; i < rs->preset.n_textures; i++) {
    AndroidGlslTextureDesc *tex = &rs->preset.textures[i];
    glGenTextures(1, &rs->lut_tex[i]);
    glBindTexture(GL_TEXTURE_2D, rs->lut_tex[i]);
    if (!tex->path_rel[0]) {
      static const uint8_t black[4] = {0, 0, 0, 255};
      rs->lut_w[i] = rs->lut_h[i] = 1;
      glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA,
                   GL_UNSIGNED_BYTE, black);
      apply_sampling(1, 1, tex->linear != 0, tex->wrap_mode, false);
      continue;
    }
    int w = 0, h = 0, channels = 0;
    unsigned char *pixels =
        stbi_load(tex->path, &w, &h, &channels, 4);
    if (!pixels) {
      snprintf(error, (size_t)error_size,
               "texture '%s': cannot load PNG '%s'", tex->id, tex->path);
      goto fail;
    }
    rs->lut_w[i] = w;
    rs->lut_h[i] = h;
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA,
                 GL_UNSIGNED_BYTE, pixels);
    stbi_image_free(pixels);
    if (apply_sampling(w, h, tex->linear != 0, tex->wrap_mode,
                       tex->mipmap != 0))
      preset_note(&rs->preset,
                  "texture '%s' NPOT: wrap/mipmap restricted (GLES2)",
                  tex->id);
    if (tex->mipmap && is_pot(w) && is_pot(h))
      glGenerateMipmap(GL_TEXTURE_2D);
  }
  glBindTexture(GL_TEXTURE_2D, 0);
  glGenTextures(8, rs->input_ring);

  for (int i = 0; i < rs->preset.n_pass; i++) free(sources[i]);
  return rs;

fail:
  for (int i = 0; i < kAndroidGlslMaxPasses; i++) free(sources[i]);
  runtime_destroy(rs);
  return NULL;
}

static bool ensure_loaded(void) {
  if (!g_load_pending) return g_shader != NULL;
  g_load_pending = false;
  char error[1024] = "";
  RuntimeShader *loaded = runtime_load(g_requested_path, g_requested_name,
                                       g_requested_kind, error,
                                       sizeof error);
  if (!loaded) {
    copy_str(g_last_error, sizeof g_last_error, error);
    snprintf(g_failed_attempt, sizeof g_failed_attempt,
             "'%.80s' (%.160s): %.240s", g_requested_name,
             g_requested_path, error);
    /* Previous good shader (if any) keeps rendering. */
    return g_shader != NULL;
  }
  runtime_destroy(g_shader);
  g_shader = loaded;
  g_failed_attempt[0] = 0;
  g_last_error[0] = 0;
  g_render_failed = false;
  return true;
}

#endif /* ANDROID_GLSL_HAVE_GL */

/* ── Public runtime API ──────────────────────────────────────────────── */

static bool kind_is_preset(int kind) {
  return kind == kAndroidShaderBundledPreset ||
         kind == kAndroidShaderUserPreset;
}

void android_glsl_request_shader(const char *path, const char *name,
                                 int kind) {
  if (kind < 0 || kind > kAndroidShaderUserPreset) kind = kAndroidShaderNone;
  g_requested_kind = kind;
  copy_str(g_requested_path, sizeof g_requested_path, path ? path : "");
  copy_str(g_requested_name, sizeof g_requested_name,
           name && name[0] ? name : (path ? path : ""));
  g_render_failed = false;
  if (!kind_is_preset(kind)) {
    g_load_pending = false;
    return;
  }
  if (!g_requested_path[0]) {
    g_load_pending = false;
    snprintf(g_last_error, sizeof g_last_error,
             "preset '%s' selected with empty path", g_requested_name);
    snprintf(g_failed_attempt, sizeof g_failed_attempt,
             "'%s': empty path", g_requested_name);
    return;
  }
#if ANDROID_GLSL_HAVE_GL
  /* Re-selecting the already-loaded preset is a no-op (params keep their
   * values); a different path loads at the next present. */
  if (g_shader && strcmp(g_shader->path, g_requested_path) == 0 &&
      g_shader->kind == kind) {
    g_load_pending = false;
    copy_str(g_shader->name, sizeof g_shader->name, g_requested_name);
    return;
  }
#endif
  g_load_pending = true;
}

void android_glsl_set_param(const char *id, float value) {
  if (!id || !id[0]) return;
  for (int i = 0; i < g_n_explicit; i++) {
    if (strcmp(g_explicit[i].id, id) == 0) {
      g_explicit[i].value = value;
      goto apply;
    }
  }
  if (g_n_explicit < ANDROID_GLSL_MAX_EXPLICIT) {
    copy_str(g_explicit[g_n_explicit].id,
             sizeof g_explicit[g_n_explicit].id, id);
    g_explicit[g_n_explicit].value = value;
    g_n_explicit++;
  }
apply:
#if ANDROID_GLSL_HAVE_GL
  if (g_shader) {
    AndroidGlslParamDesc *p =
        android_glsl_preset_find_param(&g_shader->preset, id);
    if (p) {
      float v = value;
      if (p->has_pragma && p->max_value > p->min_value) {
        if (v < p->min_value) v = p->min_value;
        if (v > p->max_value) v = p->max_value;
      }
      p->value = v;
      p->explicit_user = 1;
      p->curvature_forced = 0;
    }
  }
#endif
}

void android_glsl_reset_params(void) {
  g_n_explicit = 0;
#if ANDROID_GLSL_HAVE_GL
  if (g_shader)
    android_glsl_preset_apply_defaults(&g_shader->preset, NULL, NULL, 0);
#endif
}

bool android_glsl_param_value(const char *id, float *out) {
  if (!id) return false;
#if ANDROID_GLSL_HAVE_GL
  if (g_shader) {
    AndroidGlslParamDesc *p =
        android_glsl_preset_find_param(&g_shader->preset, id);
    if (p) { if (out) *out = p->value; return true; }
  }
#endif
  for (int i = 0; i < g_n_explicit; i++)
    if (strcmp(g_explicit[i].id, id) == 0) {
      if (out) *out = g_explicit[i].value;
      return true;
    }
  return false;
}

bool android_glsl_is_active(void) {
  if (!kind_is_preset(g_requested_kind) || !g_requested_path[0])
    return false;
#if ANDROID_GLSL_HAVE_GL
  if (g_load_pending) return true; /* will attempt at next present */
  return g_shader != NULL && !g_render_failed;
#else
  return false;
#endif
}

bool android_glsl_selected_preset_rendering(void) {
  if (!kind_is_preset(g_requested_kind) || g_load_pending ||
      g_render_failed)
    return false;
#if ANDROID_GLSL_HAVE_GL
  return g_shader != NULL &&
         strcmp(g_shader->path, g_requested_path) == 0;
#else
  return false;
#endif
}

bool android_glsl_load_pending(void) { return g_load_pending; }

void android_glsl_stage_source(const uint8_t *argb_pixels, int pitch,
                               int width, int height) {
  if (!argb_pixels || width <= 0 || height <= 0 || pitch < width * 4) {
    g_stage_w = g_stage_h = 0;
    return;
  }
  size_t need = (size_t)width * (size_t)height * 4;
  if (need > g_stage_cap) {
    uint8_t *grown = (uint8_t *)realloc(g_stage_rgba, need);
    if (!grown) { g_stage_w = g_stage_h = 0; return; }
    g_stage_rgba = grown;
    g_stage_cap = need;
  }
  /* SDL_PIXELFORMAT_ARGB8888 in memory (little-endian) is B,G,R,A with a
   * zero alpha byte; GLES2 has no core BGRA upload, so swizzle to RGBA
   * with opaque alpha. The frame is small (<=512x448), this is cheap. */
  for (int y = 0; y < height; y++) {
    const uint8_t *src = argb_pixels + (size_t)y * (size_t)pitch;
    uint8_t *dst = g_stage_rgba + (size_t)y * (size_t)width * 4;
    for (int x = 0; x < width; x++) {
      dst[x * 4 + 0] = src[x * 4 + 2];
      dst[x * 4 + 1] = src[x * 4 + 1];
      dst[x * 4 + 2] = src[x * 4 + 0];
      dst[x * 4 + 3] = 255;
    }
  }
  g_stage_w = width;
  g_stage_h = height;
}

#if ANDROID_GLSL_HAVE_GL

/* Saved GL state SDL_Renderer relies on. */
typedef struct GlState {
  GLint program, array_buffer, framebuffer, active_texture;
  GLint viewport[4], scissor_box[4];
  GLboolean scissor, blend, depth, cull;
  GLboolean color_mask[4];
  GLint texture_binding[16];
  int n_texture_units;
  struct {
    GLint index;
    GLint enabled;
    GLint size, type, normalized, stride, buffer;
    GLvoid *pointer;
  } attribs[16];
  int n_attribs;
} GlState;

static void gl_state_save(GlState *s, int texture_units,
                          const GLint *attrib_indices, int n_attribs) {
  memset(s, 0, sizeof *s);
  glGetIntegerv(GL_CURRENT_PROGRAM, &s->program);
  glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &s->array_buffer);
  glGetIntegerv(GL_FRAMEBUFFER_BINDING, &s->framebuffer);
  glGetIntegerv(GL_ACTIVE_TEXTURE, &s->active_texture);
  glGetIntegerv(GL_VIEWPORT, s->viewport);
  glGetIntegerv(GL_SCISSOR_BOX, s->scissor_box);
  s->scissor = glIsEnabled(GL_SCISSOR_TEST);
  s->blend = glIsEnabled(GL_BLEND);
  s->depth = glIsEnabled(GL_DEPTH_TEST);
  s->cull = glIsEnabled(GL_CULL_FACE);
  glGetBooleanv(GL_COLOR_WRITEMASK, s->color_mask);
  if (texture_units > 16) texture_units = 16;
  s->n_texture_units = texture_units;
  for (int i = 0; i < texture_units; i++) {
    glActiveTexture((GLenum)(GL_TEXTURE0 + i));
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &s->texture_binding[i]);
  }
  if (n_attribs > 16) n_attribs = 16;
  s->n_attribs = 0;
  for (int i = 0; i < n_attribs; i++) {
    GLint index = attrib_indices[i];
    if (index < 0) continue;
    bool dup = false;
    for (int j = 0; j < s->n_attribs; j++)
      if (s->attribs[j].index == index) dup = true;
    if (dup) continue;
    int slot = s->n_attribs++;
    s->attribs[slot].index = index;
    glGetVertexAttribiv((GLuint)index, GL_VERTEX_ATTRIB_ARRAY_ENABLED,
                        &s->attribs[slot].enabled);
    glGetVertexAttribiv((GLuint)index, GL_VERTEX_ATTRIB_ARRAY_SIZE,
                        &s->attribs[slot].size);
    glGetVertexAttribiv((GLuint)index, GL_VERTEX_ATTRIB_ARRAY_TYPE,
                        &s->attribs[slot].type);
    glGetVertexAttribiv((GLuint)index, GL_VERTEX_ATTRIB_ARRAY_NORMALIZED,
                        &s->attribs[slot].normalized);
    glGetVertexAttribiv((GLuint)index, GL_VERTEX_ATTRIB_ARRAY_STRIDE,
                        &s->attribs[slot].stride);
    glGetVertexAttribiv((GLuint)index,
                        GL_VERTEX_ATTRIB_ARRAY_BUFFER_BINDING,
                        &s->attribs[slot].buffer);
    glGetVertexAttribPointerv((GLuint)index,
                              GL_VERTEX_ATTRIB_ARRAY_POINTER,
                              &s->attribs[slot].pointer);
  }
}

static void gl_state_restore(const GlState *s) {
  for (int i = 0; i < s->n_attribs; i++) {
    GLint index = s->attribs[i].index;
    glBindBuffer(GL_ARRAY_BUFFER, (GLuint)s->attribs[i].buffer);
    glVertexAttribPointer((GLuint)index, s->attribs[i].size,
                          (GLenum)s->attribs[i].type,
                          (GLboolean)s->attribs[i].normalized,
                          s->attribs[i].stride, s->attribs[i].pointer);
    if (s->attribs[i].enabled) glEnableVertexAttribArray((GLuint)index);
    else glDisableVertexAttribArray((GLuint)index);
  }
  for (int i = 0; i < s->n_texture_units; i++) {
    glActiveTexture((GLenum)(GL_TEXTURE0 + i));
    glBindTexture(GL_TEXTURE_2D, (GLuint)s->texture_binding[i]);
  }
  glActiveTexture((GLenum)s->active_texture);
  glBindBuffer(GL_ARRAY_BUFFER, (GLuint)s->array_buffer);
  glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)s->framebuffer);
  glUseProgram((GLuint)s->program);
  glViewport(s->viewport[0], s->viewport[1], s->viewport[2],
             s->viewport[3]);
  glScissor(s->scissor_box[0], s->scissor_box[1], s->scissor_box[2],
            s->scissor_box[3]);
  if (s->scissor) glEnable(GL_SCISSOR_TEST); else glDisable(GL_SCISSOR_TEST);
  if (s->blend) glEnable(GL_BLEND); else glDisable(GL_BLEND);
  if (s->depth) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
  if (s->cull) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE);
  glColorMask(s->color_mask[0], s->color_mask[1], s->color_mask[2],
              s->color_mask[3]);
}

static void set_size_uniform(GLint location, GLenum type, int w, int h) {
  if (location < 0) return;
  if (type == GL_FLOAT_VEC4) {
    float v[4] = { (float)w, (float)h,
                   w ? 1.0f / (float)w : 0.0f,
                   h ? 1.0f / (float)h : 0.0f };
    glUniform4fv(location, 1, v);
  } else {
    float v[2] = { (float)w, (float)h };
    glUniform2fv(location, 1, v);
  }
}

typedef struct BindCtx {
  int unit;
  const float *texcoords;
  GLint attribs[16];
  int n_attribs;
} BindCtx;

static void bind_texture(BindCtx *ctx, GLint location, GLuint texture) {
  if (location < 0 || ctx->unit >= 16) return;
  glActiveTexture((GLenum)(GL_TEXTURE0 + ctx->unit));
  glBindTexture(GL_TEXTURE_2D, texture);
  glUniform1i(location, ctx->unit);
  ctx->unit++;
}

static void bind_attrib(BindCtx *ctx, GLint index, const float *coords) {
  if (index < 0) return;
  glVertexAttribPointer((GLuint)index, 2, GL_FLOAT, GL_FALSE, 0, coords);
  glEnableVertexAttribArray((GLuint)index);
  if (ctx->n_attribs < 16) ctx->attribs[ctx->n_attribs++] = index;
}

static void bind_tex_uniform(BindCtx *ctx, const TexUniformLoc *loc,
                             GLuint texture, int w, int h) {
  bind_texture(ctx, loc->texture, texture);
  set_size_uniform(loc->input_size, loc->input_size_type, w, h);
  set_size_uniform(loc->texture_size, loc->texture_size_type, w, h);
  bind_attrib(ctx, loc->texcoord_attrib, ctx->texcoords);
}

/* (Re)allocate a pass output texture pair at w x h and clear both, so
 * PassPrev reads black rather than garbage on the first frame. */
static bool pass_allocate(RuntimePass *p, int w, int h) {
  if (p->width == w && p->height == h) return true;
  for (int i = 0; i < 2; i++) {
    glBindTexture(GL_TEXTURE_2D, p->tex[i]);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA,
                 GL_UNSIGNED_BYTE, NULL);
    apply_sampling(w, h, true, kAndroidGlslWrapClampToEdge, false);
  }
  glBindFramebuffer(GL_FRAMEBUFFER, p->fbo);
  for (int i = 0; i < 2; i++) {
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                           GL_TEXTURE_2D, p->tex[i], 0);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) !=
        GL_FRAMEBUFFER_COMPLETE)
      return false;
    glViewport(0, 0, w, h);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
  }
  p->width = w;
  p->height = h;
  return true;
}

#endif /* ANDROID_GLSL_HAVE_GL */

bool android_glsl_render(int output_w, int output_h,
                         int rect_x, int rect_y, int rect_w, int rect_h) {
  (void)rect_x; (void)rect_y; /* used by the GL path below */
  if (!kind_is_preset(g_requested_kind)) return false;
  if (rect_w <= 0 || rect_h <= 0 || output_w <= 0 || output_h <= 0)
    return false;
  if (!g_stage_rgba || g_stage_w <= 0 || g_stage_h <= 0) {
    copy_str(g_last_error, sizeof g_last_error, "no staged source frame");
    return false;
  }
#if !ANDROID_GLSL_HAVE_GL
  copy_str(g_last_error, sizeof g_last_error,
           "GLES2 shader runtime unavailable in this build");
  return false;
#else
  if (!ensure_loaded()) return false;
  RuntimeShader *rs = g_shader;
  if (g_render_failed && g_render_failed_w == rect_w &&
      g_render_failed_h == rect_h)
    return false;

  /* Collect attribute indices across passes for state save. */
  GLint attrib_indices[16];
  int n_attrib_indices = 0;
  for (int i = 0; i < rs->preset.n_pass && n_attrib_indices < 14; i++) {
    RuntimePass *p = &rs->passes[i];
    GLint candidates[4] = { p->vertex_coord, p->lut_texcoord,
                            p->top.texcoord_attrib,
                            p->orig.texcoord_attrib };
    for (int c = 0; c < 4 && n_attrib_indices < 16; c++)
      if (candidates[c] >= 0)
        attrib_indices[n_attrib_indices++] = candidates[c];
  }
  GlState saved;
  gl_state_save(&saved, 16, attrib_indices, n_attrib_indices);
  /* Drain stale errors so the checks below are ours. */
  while (glGetError() != GL_NO_ERROR) { }

  glDisable(GL_BLEND);
  glDisable(GL_DEPTH_TEST);
  glDisable(GL_CULL_FACE);
  glDisable(GL_SCISSOR_TEST);
  glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
  glBindBuffer(GL_ARRAY_BUFFER, 0);

  static const float kPositions[8] = { 0,0, 1,0, 0,1, 1,1 };
  static const float kTexCoords[8] = { 0,0, 1,0, 0,1, 1,1 };
  static const float kTexCoordsFlipped[8] = { 0,1, 1,1, 0,0, 1,0 };
  static const float kMvp[16] = {
     2.0f, 0.0f, 0.0f, 0.0f,
     0.0f, 2.0f, 0.0f, 0.0f,
     0.0f, 0.0f, -1.0f, 0.0f,
    -1.0f, -1.0f, 0.0f, 1.0f,
  };

  /* Upload the source into this frame's ring slot. Input sampling follows
   * pass 0's filter_linear/wrap_mode (the preset's rules); the drawer's
   * Filter row only applies when no preset is active. */
  int slot = (int)(rs->frame_count & 7);
  GLuint input_tex = rs->input_ring[slot];
  const AndroidGlslPassDesc *pass0 = &rs->preset.passes[0];
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, input_tex);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, g_stage_w, g_stage_h, 0,
               GL_RGBA, GL_UNSIGNED_BYTE, g_stage_rgba);
  bool restricted = apply_sampling(
      g_stage_w, g_stage_h, pass0->filter_linear == 1, pass0->wrap_mode,
      pass0->mipmap_input != 0);
  if (restricted && !rs->npot_note_done) {
    rs->npot_note_done = true;
    preset_note(&rs->preset,
                "input %dx%d NPOT: wrap/mipmap restricted (GLES2)",
                g_stage_w, g_stage_h);
  }
  if (pass0->mipmap_input && is_pot(g_stage_w) && is_pot(g_stage_h))
    glGenerateMipmap(GL_TEXTURE_2D);
  rs->input_w = g_stage_w;
  rs->input_h = g_stage_h;

  int in_w = g_stage_w, in_h = g_stage_h;
  GLuint in_tex = input_tex;
  bool ok = true;
  for (int i = 0; i < rs->preset.n_pass && ok; i++) {
    RuntimePass *p = &rs->passes[i];
    const AndroidGlslPassDesc *desc = &rs->preset.passes[i];
    bool last = i == rs->preset.n_pass - 1;
    int out_w = 0, out_h = 0;
    android_glsl_compute_pass_size(desc, in_w, in_h, rect_w, rect_h, last,
                                   &out_w, &out_h);
    p->last_out_w = out_w;
    p->last_out_h = out_h;
    p->cur ^= 1;

    if (!last) {
      if (!pass_allocate(p, out_w, out_h)) {
        snprintf(g_last_error, sizeof g_last_error,
                 "pass %d framebuffer %dx%d incomplete", i, out_w, out_h);
        ok = false;
        break;
      }
      glBindFramebuffer(GL_FRAMEBUFFER, p->fbo);
      glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                             GL_TEXTURE_2D, p->tex[p->cur], 0);
      glViewport(0, 0, out_w, out_h);
    } else {
      glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)saved.framebuffer);
      /* Present rect y is from the top; GL viewport y from the bottom. */
      glViewport(rect_x, output_h - (rect_y + rect_h), rect_w, rect_h);
    }

    /* Sampling of this pass's input texture follows this pass's
     * filter_linear/wrap_mode (pass 0's input was set above; reapplying
     * is harmless and covers intermediate textures). */
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, in_tex);
    apply_sampling(in_w, in_h, desc->filter_linear == 1, desc->wrap_mode,
                   desc->mipmap_input != 0);
    if (desc->mipmap_input && is_pot(in_w) && is_pot(in_h))
      glGenerateMipmap(GL_TEXTURE_2D);

    glUseProgram(p->program);
    if (p->mvp >= 0) glUniformMatrix4fv(p->mvp, 1, GL_FALSE, kMvp);
    set_size_uniform(p->output_size, p->output_size_type, out_w, out_h);
    int frame_count = desc->frame_count_mod > 0
        ? (int)(rs->frame_count % (unsigned)desc->frame_count_mod)
        : (int)rs->frame_count;
    if (p->frame_count >= 0) {
      if (p->frame_count_type == GL_FLOAT)
        glUniform1f(p->frame_count, (float)frame_count);
      else
        glUniform1i(p->frame_count, frame_count);
    }
    if (p->frame_direction >= 0) {
      if (p->frame_direction_type == GL_FLOAT)
        glUniform1f(p->frame_direction, 1.0f);
      else
        glUniform1i(p->frame_direction, 1);
    }

    BindCtx ctx;
    memset(&ctx, 0, sizeof ctx);
    ctx.texcoords = last ? kTexCoordsFlipped : kTexCoords;
    bind_attrib(&ctx, p->vertex_coord, kPositions);
    bind_attrib(&ctx, p->lut_texcoord, ctx.texcoords);
    bind_tex_uniform(&ctx, &p->top, in_tex, in_w, in_h);
    bind_tex_uniform(&ctx, &p->orig, input_tex, g_stage_w, g_stage_h);
    for (int j = 0; j < 7; j++) {
      if (p->prev[j].texture < 0 && p->prev[j].texcoord_attrib < 0)
        continue;
      /* Prev = previous input frame, Prev1 = two frames ago, ...;
       * before enough frames exist, substitute the current input. */
      GLuint tex = input_tex;
      if (rs->frame_count > (unsigned)j)
        tex = rs->input_ring[(rs->frame_count - 1 - (unsigned)j) & 7];
      bind_tex_uniform(&ctx, &p->prev[j], tex, g_stage_w, g_stage_h);
    }
    for (int j = 0; j < rs->preset.n_pass; j++) {
      RuntimePass *other = &rs->passes[j];
      int other_w = j == rs->preset.n_pass - 1 ? rect_w : other->width;
      int other_h = j == rs->preset.n_pass - 1 ? rect_h : other->height;
      if (other_w <= 0) { other_w = g_stage_w; other_h = g_stage_h; }
      if (j < i && (p->pass[j].texture >= 0 ||
                    p->pass[j].texcoord_attrib >= 0))
        bind_tex_uniform(&ctx, &p->pass[j], other->tex[other->cur],
                         other_w, other_h);
      if ((p->pass_prev[j].texture >= 0 ||
           p->pass_prev[j].texcoord_attrib >= 0) &&
          other->width > 0)
        bind_tex_uniform(&ctx, &p->pass_prev[j], other->tex[other->cur ^ 1],
                         other_w, other_h);
      if (rs->preset.passes[j].alias[0] &&
          (p->alias[j].texture >= 0 || p->alias[j].texcoord_attrib >= 0)) {
        /* Alias of an earlier pass = its current output; of this or a
         * later pass = its previous-frame output (feedback style). */
        GLuint tex = (j < i) ? other->tex[other->cur]
                             : other->tex[other->cur ^ 1];
        if (other->width > 0 || j < i)
          bind_tex_uniform(&ctx, &p->alias[j], tex, other_w, other_h);
      }
    }
    for (int t = 0; t < rs->preset.n_textures; t++)
      bind_texture(&ctx, p->lut[t], rs->lut_tex[t]);
    for (int t = 0; t < rs->preset.n_params; t++)
      if (p->param_loc[t] >= 0)
        glUniform1f(p->param_loc[t], rs->preset.params[t].value);

    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    for (int a = 0; a < ctx.n_attribs; a++)
      glDisableVertexAttribArray((GLuint)ctx.attribs[a]);

    GLenum err = glGetError();
    if (err != GL_NO_ERROR) {
      snprintf(g_last_error, sizeof g_last_error,
               "pass %d GL error 0x%x", i, (unsigned)err);
      ok = false;
      break;
    }
    in_tex = p->tex[p->cur];
    in_w = out_w;
    in_h = out_h;
  }

  gl_state_restore(&saved);
  if (ok) {
    rs->frame_count++;
    g_render_failed = false;
    if (g_failed_attempt[0] == 0) g_last_error[0] = 0;
  } else {
    g_render_failed = true;
    g_render_failed_w = rect_w;
    g_render_failed_h = rect_h;
  }
  return ok;
#endif
}

static const char *kind_name(int kind) {
  switch (kind) {
    case kAndroidShaderSharp: return "sharp-cleanroom";
    case kAndroidShaderBundledPreset: return "bundled-preset";
    case kAndroidShaderUserPreset: return "user-preset";
    default: return "none";
  }
}

#if ANDROID_GLSL_HAVE_GL
static const char *wrap_name(int wrap) {
  switch (wrap) {
    case kAndroidGlslWrapRepeat: return "repeat";
    case kAndroidGlslWrapMirroredRepeat: return "mirrored_repeat";
    default: return "clamp_to_edge";
  }
}

static const char *scale_type_name(int type) {
  switch (type) {
    case kAndroidGlslScaleSource: return "source";
    case kAndroidGlslScaleViewport: return "viewport";
    case kAndroidGlslScaleAbsolute: return "absolute";
    default: return "default";
  }
}
#endif

int android_glsl_diagnostics(char *buf, int buf_size) {
  if (!buf || buf_size <= 0) return 0;
  int used = 0;
#define DIAG_APPEND(...)                                                  \
  do {                                                                    \
    if (used < buf_size - 1) {                                            \
      int wrote = snprintf(buf + used, (size_t)(buf_size - used),        \
                           __VA_ARGS__);                                  \
      if (wrote > 0) used += wrote;                                       \
      if (used >= buf_size) used = buf_size - 1;                          \
    }                                                                     \
  } while (0)

  DIAG_APPEND("shader selection: %s (kind %s)\n",
              g_requested_name[0] ? g_requested_name : "(none)",
              kind_name(g_requested_kind));
  if (kind_is_preset(g_requested_kind))
    DIAG_APPEND("shader path: %s\n", g_requested_path);
#if ANDROID_GLSL_HAVE_GL
  if (g_load_pending) {
    DIAG_APPEND("shader state: load pending (next present)\n");
  } else if (kind_is_preset(g_requested_kind) && g_shader &&
             strcmp(g_shader->path, g_requested_path) == 0) {
    DIAG_APPEND("shader state: active preset rendering\n");
  } else if (kind_is_preset(g_requested_kind) && g_shader) {
    DIAG_APPEND("shader state: requested preset failed; previous shader "
                "'%s' still rendering\n", g_shader->name);
  } else if (kind_is_preset(g_requested_kind)) {
    DIAG_APPEND("shader state: preset inactive; fallback present path\n");
  } else if (g_shader) {
    DIAG_APPEND("shader state: preset '%s' loaded but not selected\n",
                g_shader->name);
  } else {
    DIAG_APPEND("shader state: no preset loaded\n");
  }
  if (g_render_failed)
    DIAG_APPEND("shader render: failed at %dx%d, fallback in use\n",
                g_render_failed_w, g_render_failed_h);
  if (g_failed_attempt[0])
    DIAG_APPEND("shader failed attempt: %s\n", g_failed_attempt);
  else if (g_last_error[0])
    DIAG_APPEND("shader last error: %s\n", g_last_error);

  if (g_shader) {
    RuntimeShader *rs = g_shader;
    DIAG_APPEND("loaded shader: %s (kind %s)\n", rs->name,
                kind_name(rs->kind));
    DIAG_APPEND("loaded path: %s\n", rs->path);
    DIAG_APPEND("passes: %d  frame count: %u\n", rs->preset.n_pass,
                rs->frame_count);
    DIAG_APPEND("input sampling: pass0 filter_linear=%s wrap=%s "
                "(preset rules; Filter row applies only with no preset)\n",
                rs->preset.passes[0].filter_linear == 1 ? "linear"
                                                        : "nearest",
                wrap_name(rs->preset.passes[0].wrap_mode));
    for (int i = 0; i < rs->preset.n_pass; i++) {
      const AndroidGlslPassDesc *d = &rs->preset.passes[i];
      RuntimePass *p = &rs->passes[i];
      DIAG_APPEND(" pass %d: %s out=%dx%d filter=%s wrap=%s "
                  "scale_type=%s/%s scale=%.3g/%.3g%s%s compile=%s\n",
                  i, d->shader_rel, p->last_out_w, p->last_out_h,
                  d->filter_linear == 1 ? "linear" : "nearest",
                  wrap_name(d->wrap_mode),
                  scale_type_name(d->scale_type_x),
                  scale_type_name(d->scale_type_y),
                  (double)d->scale_x, (double)d->scale_y,
                  d->alias[0] ? " alias=" : "", d->alias,
                  p->compile_status);
    }
    for (int i = 0; i < rs->preset.n_textures; i++)
      DIAG_APPEND(" texture %s: %s %dx%d linear=%d wrap=%s mipmap=%d\n",
                  rs->preset.textures[i].id, rs->preset.textures[i].path,
                  rs->lut_w[i], rs->lut_h[i],
                  rs->preset.textures[i].linear,
                  wrap_name(rs->preset.textures[i].wrap_mode),
                  rs->preset.textures[i].mipmap);
    DIAG_APPEND("params: %d\n", rs->preset.n_params);
    for (int i = 0; i < rs->preset.n_params; i++) {
      const AndroidGlslParamDesc *p = &rs->preset.params[i];
      DIAG_APPEND(" param %s=%.4g (default %.4g min %.4g max %.4g "
                  "step %.4g \"%s\")%s%s\n",
                  p->id, (double)p->value, (double)p->default_value,
                  (double)p->min_value, (double)p->max_value,
                  (double)p->step, p->label,
                  p->explicit_user ? " [explicit]" : "",
                  p->curvature_forced
                      ? " [curvature forced 0 until explicitly set]"
                      : "");
    }
    if (rs->preset.notes[0])
      DIAG_APPEND("preset notes: %s\n", rs->preset.notes);
    DIAG_APPEND("prescale: n/a (preset pass sizes above)\n");
  }
#else
  DIAG_APPEND("shader state: GLES2 runtime unavailable in this build\n");
  if (g_render_failed)
    DIAG_APPEND("shader render: failed at %dx%d, fallback in use\n",
                g_render_failed_w, g_render_failed_h);
  if (g_last_error[0])
    DIAG_APPEND("shader last error: %s\n", g_last_error);
#endif
#undef DIAG_APPEND
  buf[used < buf_size ? used : buf_size - 1] = 0;
  return used;
}

int android_glsl_param_count(void) {
#if ANDROID_GLSL_HAVE_GL
  return g_shader ? g_shader->preset.n_params : 0;
#else
  return 0;
#endif
}

bool android_glsl_param_info(int index, char *id, int id_size,
    char *label, int label_size, float *default_value, float *min_value,
    float *max_value, float *step, float *value) {
#if ANDROID_GLSL_HAVE_GL
  if (!g_shader || index < 0 || index >= g_shader->preset.n_params)
    return false;
  const AndroidGlslParamDesc *p = &g_shader->preset.params[index];
  if (id) copy_str(id, id_size, p->id);
  if (label) copy_str(label, label_size, p->label);
  if (default_value) *default_value = p->default_value;
  if (min_value) *min_value = p->min_value;
  if (max_value) *max_value = p->max_value;
  if (step) *step = p->step;
  if (value) *value = p->value;
  return true;
#else
  (void)index; (void)id; (void)id_size; (void)label; (void)label_size;
  (void)default_value; (void)min_value; (void)max_value; (void)step;
  (void)value;
  return false;
#endif
}

void android_glsl_shutdown(void) {
#if ANDROID_GLSL_HAVE_GL
  runtime_destroy(g_shader);
  g_shader = NULL;
#endif
  g_load_pending = false;
}
