/* Android UI thread requests are consumed only on the emulation thread. */
#include "android_host.h"
#include <ctype.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "common_rtl.h"
#include "host_main.h"
#include "android_diag_append.h"
#include "../execution_mode.h"
#include "desktop/config.h"
static _Atomic uint32_t buttons;
static _Atomic int pause_request = -1, quit_request, aspect_request = -1, filter_request = -1;
static _Atomic int integer_request = -1, volume_request = -1, reset_request;
/* Sequenced save requests + completion status (android_save_queue.h).
 * The mutex owns the queue; the status atomics let the UI thread poll
 * completion without locking. Status fields are stored before the
 * sequence, which is the publication point. */
static pthread_mutex_t save_queue_mutex = PTHREAD_MUTEX_INITIALIZER;
static AndroidSaveQueue save_queue = { .next_sequence = 1 };
static _Atomic int save_status_sequence, save_status_op, save_status_result;
static _Atomic int save_status_slot = -1, save_status_pending;
static _Atomic int sram_flush_result; /* kAndroidSaveResult_* */
static int enqueue_save_request(int op, int slot) {
  pthread_mutex_lock(&save_queue_mutex);
  int sequence = android_save_queue_push(&save_queue, op, slot);
  atomic_store(&save_status_pending, save_queue.count);
  pthread_mutex_unlock(&save_queue_mutex);
  if (!sequence)
    fprintf(stderr, "[saves] Android save queue full; request dropped\n");
  return sequence;
}
static void publish_save_status(const AndroidSaveRequest *request, bool ok) {
  atomic_store(&save_status_op, request->op);
  atomic_store(&save_status_result,
               ok ? kAndroidSaveResult_Ok : kAndroidSaveResult_Failed);
  atomic_store(&save_status_slot, request->slot);
  atomic_store(&save_status_sequence, request->sequence);
}
int snesrecomp_android_save_status_sequence(void) {
  return atomic_load(&save_status_sequence);
}
int snesrecomp_android_save_status_op(void) {
  return atomic_load(&save_status_op);
}
int snesrecomp_android_save_status_result(void) {
  return atomic_load(&save_status_result);
}
int snesrecomp_android_save_status_slot(void) {
  return atomic_load(&save_status_slot);
}
int snesrecomp_android_save_status_pending(void) {
  return atomic_load(&save_status_pending);
}
int snesrecomp_android_save_status(int *op, int *result, int *slot,
                                   int *pending) {
  for (;;) {
    int sequence = atomic_load(&save_status_sequence);
    int op_value = atomic_load(&save_status_op);
    int result_value = atomic_load(&save_status_result);
    int slot_value = atomic_load(&save_status_slot);
    if (atomic_load(&save_status_sequence) == sequence) {
      if (op) *op = op_value;
      if (result) *result = result_value;
      if (slot) *slot = slot_value;
      if (pending) *pending = atomic_load(&save_status_pending);
      return sequence;
    }
  }
}
static _Atomic int screen_percent = 100, speed_multiplier = 1;
void snesrecomp_android_input(uint32_t value) { atomic_store(&buttons,value & 0xfff); }
void snesrecomp_android_pause(int value) {
  atomic_store(&buttons,0); atomic_store(&pause_request,!!value);
}
void snesrecomp_android_quit(void) {
  atomic_store(&buttons,0); atomic_store(&quit_request,1);
}
/* Exit sequencing for the Java drawer: 0 = no quit, 1 = quit consumed
 * on the emulation thread (queued saves + pause SRAM flush already
 * ran earlier in the same commands pass), 2 = host loop exited and
 * the final SRAM write completed. Java polls this before finishing
 * the activity, so finishAffinity can never tear the SDL thread down
 * ahead of the flush. */
static _Atomic int quit_state;
static _Atomic int reset_count;
int snesrecomp_android_quit_state(void) { return atomic_load(&quit_state); }
void snesrecomp_android_note_exit_flushed(void) {
  atomic_store(&quit_state,2);
}
int snesrecomp_android_slot(int save) {
  return snesrecomp_android_slot_index(save,0);
}
int snesrecomp_android_slot_index(int save,int slot) {
  return enqueue_save_request(
      save ? kAndroidSaveOp_Save : kAndroidSaveOp_Load, slot);
}
void snesrecomp_android_integer_scaling(int on) { atomic_store(&integer_request,!!on); }
void snesrecomp_android_screen_percent(int percent) {
  if(percent<50) percent=50; if(percent>100) percent=100;
  atomic_store(&screen_percent,percent);
}
int snesrecomp_android_screen_percent_value(void) { return atomic_load(&screen_percent); }
void snesrecomp_android_volume(int percent) {
  if(percent<0) percent=0; if(percent>100) percent=100;
  atomic_store(&volume_request,percent);
}
void snesrecomp_android_speed(int multiplier) {
  if(multiplier<1) multiplier=1; if(multiplier>3) multiplier=3;
  atomic_store(&speed_multiplier,multiplier);
}
int snesrecomp_android_speed_value(void) { return atomic_load(&speed_multiplier); }
void snesrecomp_android_reset(void) { atomic_store(&reset_request,1); }
int snesrecomp_android_reload_sram(void) {
  return enqueue_save_request(kAndroidSaveOp_ReloadSram, -1);
}
void snesrecomp_android_aspect(int aspect) { atomic_store(&aspect_request, aspect); }
void snesrecomp_android_filter(int filter) { atomic_store(&filter_request, filter); }
uint32_t snesrecomp_android_buttons(void) { return atomic_load(&buttons); }

/* ── Screenshot capture ────────────────────────────────────────────────
 * Request/copy run on the UI/JNI thread, capture/store on the emulation
 * thread; the mutex owns the pixel buffer and dimensions, the atomic
 * state lets the host poll for pending without locking every frame.
 * Invariant: width/height/buffer are set only while state is ready. */
static pthread_mutex_t screenshot_mutex = PTHREAD_MUTEX_INITIALIZER;
static _Atomic int screenshot_state; /* 0 none 1 pending 2 ready 3 failed */
static uint8_t *screenshot_pixels;    /* packed RGBA8888, mutex-owned */
static int screenshot_width, screenshot_height;
static _Atomic int screenshot_last_width, screenshot_last_height;
static _Atomic int screenshot_last_result; /* 0 none yet 1 ok 2 failed */

void snesrecomp_android_request_screenshot(void) {
  pthread_mutex_lock(&screenshot_mutex);
  free(screenshot_pixels);
  screenshot_pixels = NULL;
  screenshot_width = screenshot_height = 0;
  atomic_store(&screenshot_state, 1);
  pthread_mutex_unlock(&screenshot_mutex);
}
int snesrecomp_android_screenshot_state(void) {
  return atomic_load(&screenshot_state);
}
int snesrecomp_android_screenshot_width(void) {
  pthread_mutex_lock(&screenshot_mutex);
  int width = screenshot_width;
  pthread_mutex_unlock(&screenshot_mutex);
  return width;
}
int snesrecomp_android_screenshot_height(void) {
  pthread_mutex_lock(&screenshot_mutex);
  int height = screenshot_height;
  pthread_mutex_unlock(&screenshot_mutex);
  return height;
}
int snesrecomp_android_screenshot_copy(uint8_t *dst, int dst_size) {
  pthread_mutex_lock(&screenshot_mutex);
  int bytes = -1;
  if (atomic_load(&screenshot_state) == 2 && dst && screenshot_pixels &&
      screenshot_width > 0 && screenshot_height > 0) {
    int needed = screenshot_width * screenshot_height * 4;
    if (dst_size >= needed) {
      memcpy(dst, screenshot_pixels, (size_t)needed);
      bytes = needed;
      free(screenshot_pixels);
      screenshot_pixels = NULL;
      screenshot_width = screenshot_height = 0;
      atomic_store(&screenshot_state, 0);
    }
  }
  pthread_mutex_unlock(&screenshot_mutex);
  return bytes;
}
void snesrecomp_android_screenshot_store(const uint8_t *rgba, int pitch,
                                        int width, int height) {
  pthread_mutex_lock(&screenshot_mutex);
  if (atomic_load(&screenshot_state) != 1) {
    pthread_mutex_unlock(&screenshot_mutex);
    return;
  }
  uint8_t *pixels = NULL;
  if (rgba && width > 0 && height > 0 && pitch >= width * 4 &&
      (int64_t)width * height <= 64 * 1024 * 1024)
    pixels = malloc((size_t)width * (size_t)height * 4);
  if (!pixels) {
    atomic_store(&screenshot_last_width, width > 0 ? width : 0);
    atomic_store(&screenshot_last_height, height > 0 ? height : 0);
    atomic_store(&screenshot_last_result, 2);
    atomic_store(&screenshot_state, 3);
    pthread_mutex_unlock(&screenshot_mutex);
    return;
  }
  for (int y = 0; y < height; y++) {
    uint8_t *row = pixels + (size_t)y * (size_t)width * 4;
    memcpy(row, rgba + (size_t)y * (size_t)pitch, (size_t)width * 4);
    /* The present rect is opaque; a zero alpha byte from the renderer
     * would make the saved image transparent in Java. */
    for (int x = 0; x < width; x++) row[x * 4 + 3] = 255;
  }
  free(screenshot_pixels);
  screenshot_pixels = pixels;
  screenshot_width = width;
  screenshot_height = height;
  atomic_store(&screenshot_last_width, width);
  atomic_store(&screenshot_last_height, height);
  atomic_store(&screenshot_last_result, 1);
  atomic_store(&screenshot_state, 2);
  pthread_mutex_unlock(&screenshot_mutex);
}
void snesrecomp_android_screenshot_store_failed(int width, int height) {
  pthread_mutex_lock(&screenshot_mutex);
  if (atomic_load(&screenshot_state) == 1) {
    atomic_store(&screenshot_last_width, width > 0 ? width : 0);
    atomic_store(&screenshot_last_height, height > 0 ? height : 0);
    atomic_store(&screenshot_last_result, 2);
    atomic_store(&screenshot_state, 3);
  }
  pthread_mutex_unlock(&screenshot_mutex);
}

/* ── Present filter / GLSL shader requests ─────────────────────────────
 * UI-thread requests queue under a mutex; the emulation thread consumes
 * them in snesrecomp_android_commands(). The GLSL runtime itself is
 * emulation-thread only, so diagnostics/parameters are snapshotted here
 * for the UI thread. */
static pthread_mutex_t shader_mutex = PTHREAD_MUTEX_INITIALIZER;
static int pending_present_filter = -1;
static int pending_shader_valid, pending_shader_kind;
static char pending_shader_path[1024], pending_shader_name[256];
static int pending_params_reset;
#define ANDROID_HOST_MAX_PENDING_PARAMS 64
static struct { char id[64]; float value; } pending_params[ANDROID_HOST_MAX_PENDING_PARAMS];
static int pending_param_count;

static _Atomic int present_filter_state; /* 0 nearest 1 linear */
static _Atomic int shader_kind_state = kAndroidShaderSharp;
static _Atomic int sharp_fallback_state;
static _Atomic int sharp_prescale_max_state;
static _Atomic int sharpness_sent_state;
static int shader_requested_sharp_named; /* emu thread */
static char shader_requested_name[256] =
    "Sharp Shimmerless (clean-room default)"; /* emu thread */

static char diag_shader_snapshot[16384];
static struct {
  char id[64], label[128];
  float default_value, min_value, max_value, step, value;
} diag_param_snapshot[kAndroidGlslMaxParams];
static int diag_param_count;

static bool contains_ci(const char *haystack, const char *needle) {
  size_t n = strlen(needle);
  if (!haystack) return false;
  for (const char *p = haystack; *p; p++) {
    size_t i = 0;
    while (i < n && p[i] &&
           tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i]))
      i++;
    if (i == n) return true;
  }
  return false;
}

void snesrecomp_android_present_filter(int filter) {
  pthread_mutex_lock(&shader_mutex);
  pending_present_filter = filter ? 1 : 0;
  pthread_mutex_unlock(&shader_mutex);
}
void snesrecomp_android_present_shader_path(const char *path,
                                            const char *name, int kind) {
  pthread_mutex_lock(&shader_mutex);
  snprintf(pending_shader_path, sizeof pending_shader_path, "%s",
           path ? path : "");
  snprintf(pending_shader_name, sizeof pending_shader_name, "%s",
           name && name[0] ? name : (path ? path : ""));
  pending_shader_kind = kind;
  pending_shader_valid = 1;
  pthread_mutex_unlock(&shader_mutex);
}
void snesrecomp_android_shader_param(const char *id, float value) {
  if (!id || !id[0]) return;
  pthread_mutex_lock(&shader_mutex);
  for (int i = 0; i < pending_param_count; i++) {
    if (strcmp(pending_params[i].id, id) == 0) {
      pending_params[i].value = value;
      pthread_mutex_unlock(&shader_mutex);
      return;
    }
  }
  if (pending_param_count < ANDROID_HOST_MAX_PENDING_PARAMS) {
    snprintf(pending_params[pending_param_count].id,
             sizeof pending_params[pending_param_count].id, "%s", id);
    pending_params[pending_param_count].value = value;
    pending_param_count++;
  }
  pthread_mutex_unlock(&shader_mutex);
}
void snesrecomp_android_shader_params_reset(void) {
  pthread_mutex_lock(&shader_mutex);
  pending_params_reset = 1;
  pending_param_count = 0;
  pthread_mutex_unlock(&shader_mutex);
}

int snesrecomp_android_present_filter_value(void) {
  return atomic_load(&present_filter_state);
}
int snesrecomp_android_shader_kind_value(void) {
  return atomic_load(&shader_kind_state);
}
int snesrecomp_android_sharp_prescale_max(void) {
  return atomic_load(&sharp_prescale_max_state);
}
bool snesrecomp_android_sharpness_sent(void) {
  return atomic_load(&sharpness_sent_state) != 0;
}
bool snesrecomp_android_sharp_fallback_active(void) {
  int kind = atomic_load(&shader_kind_state);
  if (kind != kAndroidShaderBundledPreset &&
      kind != kAndroidShaderUserPreset)
    return false;
  return shader_requested_sharp_named &&
         !android_glsl_load_pending() &&
         !android_glsl_selected_preset_rendering();
}
bool snesrecomp_android_glsl_should_attempt(void) {
  int kind = atomic_load(&shader_kind_state);
  if (kind != kAndroidShaderBundledPreset &&
      kind != kAndroidShaderUserPreset)
    return false;
  /* A Sharp preset that already failed falls back to the clean-room
   * prescale instead of rendering whatever shader was loaded before. */
  return !snesrecomp_android_sharp_fallback_active();
}

void snesrecomp_android_refresh_shader_diagnostics(void) {
  static char buf[16384];
  android_glsl_diagnostics(buf, sizeof buf);
  int count = android_glsl_param_count();
  if (count > kAndroidGlslMaxParams) count = kAndroidGlslMaxParams;
  pthread_mutex_lock(&shader_mutex);
  snprintf(diag_shader_snapshot, sizeof diag_shader_snapshot, "%s", buf);
  diag_param_count = 0;
  for (int i = 0; i < count; i++) {
    if (android_glsl_param_info(i, diag_param_snapshot[i].id,
            sizeof diag_param_snapshot[i].id,
            diag_param_snapshot[i].label,
            sizeof diag_param_snapshot[i].label,
            &diag_param_snapshot[i].default_value,
            &diag_param_snapshot[i].min_value,
            &diag_param_snapshot[i].max_value,
            &diag_param_snapshot[i].step,
            &diag_param_snapshot[i].value))
      diag_param_count = i + 1;
  }
  pthread_mutex_unlock(&shader_mutex);
  atomic_store(&sharp_fallback_state,
               snesrecomp_android_sharp_fallback_active() ? 1 : 0);
}
int snesrecomp_android_shader_param_count(void) {
  pthread_mutex_lock(&shader_mutex);
  int count = diag_param_count;
  pthread_mutex_unlock(&shader_mutex);
  return count;
}
bool snesrecomp_android_shader_param_info(int index, char *id, int id_size,
    char *label, int label_size, float *default_value, float *min_value,
    float *max_value, float *step, float *value) {
  pthread_mutex_lock(&shader_mutex);
  if (index < 0 || index >= diag_param_count) {
    pthread_mutex_unlock(&shader_mutex);
    return false;
  }
  if (id && id_size > 0)
    snprintf(id, (size_t)id_size, "%s", diag_param_snapshot[index].id);
  if (label && label_size > 0)
    snprintf(label, (size_t)label_size, "%s",
             diag_param_snapshot[index].label);
  if (default_value) *default_value = diag_param_snapshot[index].default_value;
  if (min_value) *min_value = diag_param_snapshot[index].min_value;
  if (max_value) *max_value = diag_param_snapshot[index].max_value;
  if (step) *step = diag_param_snapshot[index].step;
  if (value) *value = diag_param_snapshot[index].value;
  pthread_mutex_unlock(&shader_mutex);
  return true;
}

/* Keep g_config.video_filter describing the non-preset present path:
 * sharp (clean-room selected or Sharp preset fallback) or the Filter
 * row's nearest/linear. Preset rendering ignores it. */
static void sync_video_filter(void) {
  int kind = atomic_load(&shader_kind_state);
  if (kind == kAndroidShaderSharp ||
      snesrecomp_android_sharp_fallback_active())
    g_config.video_filter = kSnesVideoFilter_SharpShimmerless;
  else
    g_config.video_filter = atomic_load(&present_filter_state)
        ? kSnesVideoFilter_Linear : kSnesVideoFilter_Nearest;
}

static void consume_shader_requests(void) {
  int present_filter, shader_valid, shader_kind, params_reset, param_count;
  char shader_path[1024], shader_name[256];
  struct { char id[64]; float value; } params[ANDROID_HOST_MAX_PENDING_PARAMS];
  pthread_mutex_lock(&shader_mutex);
  present_filter = pending_present_filter;
  pending_present_filter = -1;
  shader_valid = pending_shader_valid;
  pending_shader_valid = 0;
  shader_kind = pending_shader_kind;
  snprintf(shader_path, sizeof shader_path, "%s", pending_shader_path);
  snprintf(shader_name, sizeof shader_name, "%s", pending_shader_name);
  params_reset = pending_params_reset;
  pending_params_reset = 0;
  param_count = pending_param_count;
  memcpy(params, pending_params, sizeof params);
  pending_param_count = 0;
  pthread_mutex_unlock(&shader_mutex);

  bool changed = false;
  if (present_filter >= 0) {
    atomic_store(&present_filter_state, present_filter);
    changed = true;
  }
  if (shader_valid) {
    if (shader_kind < 0 || shader_kind > kAndroidShaderUserPreset)
      shader_kind = kAndroidShaderNone;
    atomic_store(&shader_kind_state, shader_kind);
    snprintf(shader_requested_name, sizeof shader_requested_name, "%s",
             shader_name);
    shader_requested_sharp_named =
        contains_ci(shader_name, "sharp") ||
        contains_ci(shader_path, "sharp");
    android_glsl_request_shader(shader_path, shader_name, shader_kind);
    changed = true;
  }
  if (params_reset) {
    atomic_store(&sharp_prescale_max_state, 0);
    atomic_store(&sharpness_sent_state, 0);
    android_glsl_reset_params();
    changed = true;
  }
  for (int i = 0; i < param_count; i++) {
    if (strcmp(params[i].id, "prescale_max") == 0) {
      int cap = (int)params[i].value;
      atomic_store(&sharp_prescale_max_state, cap > 0 ? cap : 0);
    } else if (strcmp(params[i].id, "sharpness") == 0) {
      atomic_store(&sharpness_sent_state, 1);
    }
    android_glsl_set_param(params[i].id, params[i].value);
    changed = true;
  }
  if (changed) {
    sync_video_filter();
    snesrecomp_android_refresh_shader_diagnostics();
  }
}

int snesrecomp_android_commands(bool *running,uint8_t *paused) {
  int pause=atomic_exchange(&pause_request,-1);
  if(pause>=0) *paused=(uint8_t)pause;
  /* Android may kill a backgrounded app without warning, and the host only
   * writes the battery save on a clean exit, so write it whenever the
   * activity leaves the foreground — unless an SRAM import is queued:
   * save.srm already holds the imported image while live SRAM is still
   * pre-import, and flushing would overwrite the import before the
   * reload below reads it. */
  pthread_mutex_lock(&save_queue_mutex);
  bool reload_pending = android_save_queue_has_reload(&save_queue);
  pthread_mutex_unlock(&save_queue_mutex);
  if(android_save_should_flush_sram(pause,reload_pending)) {
    int flushed = RtlWriteSram();
    atomic_store(&sram_flush_result,
                 flushed ? kAndroidSaveResult_Ok : kAndroidSaveResult_Failed);
    if(!flushed)
      fprintf(stderr, "[saves] pause SRAM flush FAILED\n");
  }
  int aspect=atomic_exchange(&aspect_request,-1);
  if(aspect>=0) g_config.display_aspect=(uint8)SnesDisplayAspect_Clamp(aspect);
  int filter=atomic_exchange(&filter_request,-1);
  if(filter>=0&&filter<kSnesVideoFilter_Count) g_config.video_filter=(uint8)filter;
  /* New present-filter/shader API wins over the legacy filter request. */
  consume_shader_requests();
  int integer=atomic_exchange(&integer_request,-1);
  if(integer>=0) g_config.integer_scaling=integer!=0;
  int volume=atomic_exchange(&volume_request,-1);
  if(volume>=0) g_config.volume=volume;
  /* Drain every queued save request in request order: a save followed
   * immediately by a load (or an import) runs both, sequenced, and
   * each publishes its own completion status. */
  bool timeline_changed=false;
  for(;;) {
    AndroidSaveRequest request;
    pthread_mutex_lock(&save_queue_mutex);
    bool have = android_save_queue_pop(&save_queue,&request);
    atomic_store(&save_status_pending, save_queue.count);
    pthread_mutex_unlock(&save_queue_mutex);
    if(!have) break;
    bool ok=false;
    if(request.op==kAndroidSaveOp_Save) {
      ok = RtlSaveLoad(kSaveLoad_Save,request.slot);
    } else if(request.op==kAndroidSaveOp_Load) {
      ok = RtlSaveLoad(kSaveLoad_Load,request.slot);
      if(ok) timeline_changed=true;
    } else if(request.op==kAndroidSaveOp_ReloadSram) {
      ok = RtlReadSram() != 0;
      if(ok) { RtlReset(1); timeline_changed=true; }
      else fprintf(stderr, "[saves] SRAM reload FAILED; not resetting\n");
    }
    publish_save_status(&request,ok);
  }
  int reset=atomic_exchange(&reset_request,0);
  if(reset) {
    /* Console reset: SRAM preserved (mode 1), APU FF clock re-inits
     * inside RtlReset and the host re-applies the drawer speed
     * factor next frame, so FF/settings/shader survive the reset. */
    RtlReset(1); timeline_changed=true;
    atomic_fetch_add(&reset_count,1);
  }
  /* Quit last: queued saves/imports land before the exit SRAM flush,
   * which then writes post-import live SRAM, never the pre-import one. */
  if(atomic_load(&quit_request)) {
    *running=false;
    if(atomic_load(&quit_state)<1) atomic_store(&quit_state,1);
  }
  return timeline_changed;
}

/* ── Present diagnostics ─────────────────────────────────────────────── */
static _Atomic int diag_valid, diag_out_w, diag_out_h;
static _Atomic int diag_px, diag_py, diag_pw, diag_ph;
static _Atomic int diag_tex_w, diag_tex_h, diag_src_w, diag_src_h;
static _Atomic int diag_aspect, diag_integer, diag_ignore, diag_linear;
static _Atomic int diag_filter, diag_prescale_x, diag_prescale_y;
static _Atomic int diag_refresh_x100, diag_fps_x10;
static _Atomic long diag_presents;
static char diag_renderer[64] = "unknown";
static double diag_window_start; static long diag_window_count;
static double diag_now(void){
  struct timespec ts; clock_gettime(CLOCK_MONOTONIC,&ts);
  return ts.tv_sec + ts.tv_nsec/1e9;
}
/* FF pacing counters: emulation thread notes, UI thread reads the
 * atomics for diagnostics. Emulated and skipped share one 1s window,
 * rolled over by note_emulated_frame (skips only happen while frames
 * are being emulated, so the window cannot stall with pending skips). */
static _Atomic long diag_emulated_total, diag_skipped_total;
static _Atomic int diag_emulated_fps_x10, diag_skipped_per_sec_x10;
static _Atomic int diag_vsync_interval = 2; /* 2 = not applied yet */
static double diag_emu_window_start;
static long diag_emu_window_count, diag_skipped_window_count;
void snesrecomp_android_note_emulated_frame(void){
  atomic_fetch_add(&diag_emulated_total,1);
  double now=diag_now();
  if(diag_emu_window_start==0){diag_emu_window_start=now;
    diag_emu_window_count=0;diag_skipped_window_count=0;}
  diag_emu_window_count++;
  double elapsed=now-diag_emu_window_start;
  if(elapsed>=1.0){
    atomic_store(&diag_emulated_fps_x10,
        (int)(diag_emu_window_count/elapsed*10+0.5));
    atomic_store(&diag_skipped_per_sec_x10,
        (int)(diag_skipped_window_count/elapsed*10+0.5));
    diag_emu_window_start=now;
    diag_emu_window_count=0;diag_skipped_window_count=0;
  }
}
void snesrecomp_android_note_skipped_present(void){
  atomic_fetch_add(&diag_skipped_total,1);
  diag_skipped_window_count++;
}
void snesrecomp_android_note_vsync_interval(int interval){
  atomic_store(&diag_vsync_interval,interval);
}
void snesrecomp_android_note_present(int output_w,int output_h,
    int present_x,int present_y,int present_w,int present_h,
    int texture_w,int texture_h,int source_w,int source_h,
    int aspect,int integer_scaling,int ignore_aspect,int linear_filtering,int video_filter,int prescale_x,int prescale_y,
    double refresh_hz,const char *renderer){
  atomic_store(&diag_out_w,output_w); atomic_store(&diag_out_h,output_h);
  atomic_store(&diag_px,present_x); atomic_store(&diag_py,present_y);
  atomic_store(&diag_pw,present_w); atomic_store(&diag_ph,present_h);
  atomic_store(&diag_tex_w,texture_w); atomic_store(&diag_tex_h,texture_h);
  atomic_store(&diag_src_w,source_w); atomic_store(&diag_src_h,source_h);
  atomic_store(&diag_aspect,aspect); atomic_store(&diag_integer,!!integer_scaling);
  atomic_store(&diag_ignore,!!ignore_aspect); atomic_store(&diag_linear,!!linear_filtering);
  atomic_store(&diag_filter,video_filter); atomic_store(&diag_prescale_x,prescale_x); atomic_store(&diag_prescale_y,prescale_y);
  atomic_store(&diag_refresh_x100,(int)(refresh_hz*100+0.5));
  if(renderer && renderer[0] && strcmp(diag_renderer,renderer)!=0)
    snprintf(diag_renderer,sizeof diag_renderer,"%s",renderer);
  atomic_fetch_add(&diag_presents,1);
  double now=diag_now();
  if(diag_window_start==0){diag_window_start=now;diag_window_count=0;}
  diag_window_count++;
  double elapsed=now-diag_window_start;
  if(elapsed>=1.0){
    atomic_store(&diag_fps_x10,(int)(diag_window_count/elapsed*10+0.5));
    diag_window_start=now; diag_window_count=0;
  }
  atomic_store(&diag_valid,1);
}
static const char *save_op_name(int op){
  return op==kAndroidSaveOp_Save ? "save" :
         op==kAndroidSaveOp_Load ? "load" :
         op==kAndroidSaveOp_ReloadSram ? "reload-sram" : "none";
}
static const char *save_result_name(int result){
  return result==kAndroidSaveResult_Ok ? "ok" :
         result==kAndroidSaveResult_Failed ? "FAILED" : "none yet";
}
static int append_runtime_diagnostics(char *buf,int buf_size,int used){
  if(used<0) used=0;
  if(used>=buf_size-1) return android_diag_mark_truncated(buf,buf_size);
  int vsync=atomic_load(&diag_vsync_interval);
  const char *vsync_state =
    vsync==0 ? "off (immediate)" :
    vsync==1 ? "on (wait for panel)" :
    vsync==-1 ? "adaptive" : "not applied yet";
  int shot_state=atomic_load(&screenshot_state);
  const char *shot_state_name =
    shot_state==1 ? "pending" :
    shot_state==2 ? "ready" :
    shot_state==3 ? "failed" : "none";
  int shot_result=atomic_load(&screenshot_last_result);
  const char *shot_result_name =
    shot_result==1 ? "ok" : shot_result==2 ? "failed" : "none yet";
  used=android_diag_appendf(buf,buf_size,used,
    "native speed multiplier: %dx\n"
    "vsync interval: %d (%s)\n"
    "display refresh (last noted): %.2f Hz\n"
    "emulated fps / effective Hz (1s window): %.1f  emulated total: %ld\n"
    "FF skipped presents: %.1f/s (1s window)  total: %ld\n"
    "screenshot: state %s  last size: %dx%d  last result: %s\n"
    "native audio volume: %d%%\n"
    "dispatch fallback count: %u\n"
    "saves: last op %s slot %d result %s seq %d pending %d; "
    "pause SRAM flush %s\n",
    atomic_load(&speed_multiplier),
    vsync, vsync_state,
    atomic_load(&diag_refresh_x100)/100.0,
    atomic_load(&diag_emulated_fps_x10)/10.0,
    atomic_load(&diag_emulated_total),
    atomic_load(&diag_skipped_per_sec_x10)/10.0,
    atomic_load(&diag_skipped_total),
    shot_state_name,
    atomic_load(&screenshot_last_width),
    atomic_load(&screenshot_last_height),
    shot_result_name,
    g_config.volume,
    snesrecomp_execution_fallback_count(),
    save_op_name(atomic_load(&save_status_op)),
    atomic_load(&save_status_slot),
    save_result_name(atomic_load(&save_status_result)),
    atomic_load(&save_status_sequence),
    atomic_load(&save_status_pending),
    save_result_name(atomic_load(&sram_flush_result)));
  used=android_diag_appendf(buf,buf_size,used,
    "system: console resets this session: %d  quit state: %d "
    "(0 none, 1 consumed+flushed, 2 exit SRAM written)\n",
    atomic_load(&reset_count), atomic_load(&quit_state));
  /* Audio section still pending: a full buffer here means it is
   * being cut, even on an exact fit. */
  if(used>=buf_size-1) return android_diag_mark_truncated(buf,buf_size);
  {
    int wrote=snesrecomp_host_audio_diagnostics(buf+used,buf_size-used);
    if(wrote>0) used+=wrote;
    if(used>=buf_size-1)
      return android_diag_mark_truncated(buf,buf_size);
  }
  return used;
}
static int append_shader_diagnostics(char *buf,int buf_size,int used){
  if(used<0) used=0;
  if(used>=buf_size-1) return android_diag_mark_truncated(buf,buf_size);
  int kind=atomic_load(&shader_kind_state);
  const char *kind_name =
    kind==kAndroidShaderSharp ? "sharp-cleanroom" :
    kind==kAndroidShaderBundledPreset ? "bundled-preset" :
    kind==kAndroidShaderUserPreset ? "user-preset" : "none";
  const char *effective =
    atomic_load(&sharp_fallback_state)
        ? "clean-room sharp prescale (Sharp preset missing/failed)"
        : kind==kAndroidShaderSharp ? "clean-room sharp prescale"
        : (kind==kAndroidShaderBundledPreset||
           kind==kAndroidShaderUserPreset) ? "GLSL preset (see below)"
        : atomic_load(&present_filter_state) ? "linear" : "nearest";
  used=android_diag_appendf(buf,buf_size,used,
    "present filter: %s  shader kind: %s\n"
    "effective present path: %s\n"
    "sharp prescale cap: %d (0=unset)  sharpness param: %s\n",
    atomic_load(&present_filter_state)?"linear":"nearest",kind_name,
    effective,
    atomic_load(&sharp_prescale_max_state),
    atomic_load(&sharpness_sent_state)
        ?"sent (ignored by clean-room prescale)":"not sent");
  pthread_mutex_lock(&shader_mutex);
  used=android_diag_append(buf,buf_size,used,
                 diag_shader_snapshot[0]?diag_shader_snapshot
                     :"shader state: no preset requested yet\n");
  pthread_mutex_unlock(&shader_mutex);
  return used;
}
int snesrecomp_android_diagnostics(char *buf,int buf_size){
  if(!buf||buf_size<=0) return 0;
  if(!atomic_load(&diag_valid)){
    int used=android_diag_appendf(buf,buf_size,0,
        "native present: no frame presented yet\n");
    used=append_shader_diagnostics(buf,buf_size,used);
    return append_runtime_diagnostics(buf,buf_size,used);
  }
  int ow=atomic_load(&diag_out_w), oh=atomic_load(&diag_out_h);
  int px=atomic_load(&diag_px), py=atomic_load(&diag_py);
  int pw=atomic_load(&diag_pw), ph=atomic_load(&diag_ph);
  int tw=atomic_load(&diag_tex_w), th=atomic_load(&diag_tex_h);
  int sw=atomic_load(&diag_src_w), sh=atomic_load(&diag_src_h);
  int aspect=SnesDisplayAspect_Clamp(atomic_load(&diag_aspect));
  int par_n=1,par_d=1; SnesDisplayAspect_GetPixelAspect(aspect,&par_n,&par_d);
  double present_aspect = ph>0 ? (double)pw/ph : 0;
  double scale_x = sw>0 ? (double)pw/sw : 0;
  double scale_y = sh>0 ? (double)ph/sh : 0;
  int used=android_diag_appendf(buf,buf_size,0,
    "renderer: %s (SDL GLES present path)\n"
    "SDL render output (viewport): %dx%d\n"
    "present rect (dst): x=%d y=%d w=%d h=%d\n"
    "present aspect: %.4f (w/h)\n"
    "frame texture: %dx%d\n"
    "source frame: %dx%d\n"
    "DisplayAspect mode: %s (index %d)\n"
    "pixel aspect PAR: %d:%d (%.4f)\n"
    "scale x: %.3f  scale y: %.3f\n"
    "integer scaling: %s  screen size: %d%%  ignore aspect: %s  linear filter: %s\n"
    "video filter: %s (index %d)  prescale: %dx%d\n"
    "display refresh (SDL): %.2f Hz\n"
    "present fps (native, 1s window): %.1f  presents total: %ld\n",
    diag_renderer, ow,oh, px,py,pw,ph, present_aspect, tw,th, sw,sh,
    SnesDisplayAspect_Name(aspect), aspect, par_n,par_d,(double)par_n/par_d,
    scale_x, scale_y,
    atomic_load(&diag_integer)?"on":"off",
    atomic_load(&screen_percent),
    atomic_load(&diag_ignore)?"on":"off",
    atomic_load(&diag_linear)?"on":"off",
    SnesVideoFilter_Name(atomic_load(&diag_filter)), atomic_load(&diag_filter),
    atomic_load(&diag_prescale_x), atomic_load(&diag_prescale_y),
    atomic_load(&diag_refresh_x100)/100.0,
    atomic_load(&diag_fps_x10)/10.0,
    atomic_load(&diag_presents));
  used=append_shader_diagnostics(buf,buf_size,used);
  return append_runtime_diagnostics(buf,buf_size,used);
}
