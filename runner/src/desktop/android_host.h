#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "android_glsl.h"
#include "android_save_queue.h"
void snesrecomp_android_input(uint32_t buttons);
void snesrecomp_android_pause(int paused);
void snesrecomp_android_quit(void);
/* Exit sequencing: 0 none, 1 quit consumed on the emulation thread
 * (queued saves + pause SRAM flush already ran), 2 host loop exited
 * and the final SRAM write completed. The UI polls this before
 * finishing the activity so teardown cannot race the flush. */
int snesrecomp_android_quit_state(void);
void snesrecomp_android_note_exit_flushed(void); /* host, after final SRAM write */
int snesrecomp_android_slot(int save); /* slot 0; returns request sequence */
void snesrecomp_android_aspect(int aspect); /* 0=4:3 1=8:7 2=1:1 */
void snesrecomp_android_filter(int filter); /* enum SnesVideoFilter */
/* Queue a state save/load. Slots 0..11 are numbered, 12 is Quick
 * (SNES_SAVESTATE_QUICK_SLOT); out-of-range values clamp to that range.
 * Requests run in order on the emulation thread and are never
 * coalesced. Returns the request sequence (>=1), or 0 when the queue
 * is full and the request was not accepted. Poll the status getters
 * below for completion of that sequence. */
int snesrecomp_android_slot_index(int save,int slot);
void snesrecomp_android_integer_scaling(int on);
void snesrecomp_android_screen_percent(int percent); /* 50..100 present size */
int snesrecomp_android_screen_percent_value(void);
void snesrecomp_android_volume(int percent); /* 0..100 mixer level */
void snesrecomp_android_speed(int multiplier); /* 1..3 fast-forward */
int snesrecomp_android_speed_value(void);
void snesrecomp_android_reset(void); /* console reset */
/* Queue an SRAM re-read + reset (SRAM import), sequenced with state
 * save/load requests. A pending reload suppresses the pause SRAM
 * flush so the imported file cannot be overwritten by pre-import live
 * SRAM. Returns the request sequence, or 0 when not accepted. */
int snesrecomp_android_reload_sram(void);
/* Completion status of the most recently finished queued save
 * request, readable from any thread. Op: kAndroidSaveOp_*; result:
 * kAndroidSaveResult_*; slot: 0..12 (12=Quick) or -1. The sequence is
 * published last, so a reader that sees its request sequence also sees
 * that request's op/result/slot. Pending counts queued requests. */
int snesrecomp_android_save_status_sequence(void);
int snesrecomp_android_save_status_op(void);
int snesrecomp_android_save_status_result(void);
int snesrecomp_android_save_status_slot(void);
int snesrecomp_android_save_status_pending(void);
/* Consistent snapshot of the four status fields; returns the
 * completed sequence. Any out pointer may be NULL. */
int snesrecomp_android_save_status(int *op,int *result,int *slot,int *pending);
uint32_t snesrecomp_android_buttons(void);
/* Present-path diagnostics snapshot, noted by the host each frame and
 * formatted for the Java DIAG overlay. Returns bytes written. */
void snesrecomp_android_note_present(int output_w,int output_h,
    int present_x,int present_y,int present_w,int present_h,
    int texture_w,int texture_h,int source_w,int source_h,
    int aspect,int integer_scaling,int ignore_aspect,int linear_filtering,int video_filter,int prescale_x,int prescale_y,
    double refresh_hz,const char *renderer);
int snesrecomp_android_diagnostics(char *buf,int buf_size);
int snesrecomp_android_commands(bool *running, uint8_t *paused);

/* ── Screenshot capture (Gameplay drawer) ──────────────────────────────
 * Any thread may request; the emulation thread captures the present rect
 * in SdlRenderer_EndDraw before SDL_RenderPresent (so the Java overlay,
 * which is not part of the SDL surface, is never included; while paused
 * the paused loop keeps presenting, so the exact paused frame is taken).
 * State: 0 none, 1 pending, 2 ready, 3 failed. A new request replaces
 * any ready/failed result. Width/height describe the ready image and
 * are 0 otherwise. Copy writes packed RGBA8888, row-major, top-down
 * (alpha forced opaque: the present rect is an opaque game picture),
 * returns the byte count, and clears the ready state on success; it
 * returns -1 when not ready or when dst_size is too small (the ready
 * image is kept in the too-small case so the caller can retry). */
void snesrecomp_android_request_screenshot(void);
int snesrecomp_android_screenshot_state(void); /* 0 none 1 pending 2 ready 3 failed */
int snesrecomp_android_screenshot_width(void);
int snesrecomp_android_screenshot_height(void);
int snesrecomp_android_screenshot_copy(uint8_t *dst,int dst_size);
/* Emulation thread only: hand a captured RGBA32 rect (pitch in bytes)
 * to the store above, or record that the capture failed. No-ops unless
 * a request is pending. */
void snesrecomp_android_screenshot_store(const uint8_t *rgba,int pitch,int width,int height);
void snesrecomp_android_screenshot_store_failed(int width,int height);

/* ── Fast-forward pacing / vsync diagnostics ───────────────────────────
 * Noted by the host on the emulation thread: every simulated frame,
 * every present skipped by the FF present throttle (emulation still
 * ran), and the effective SDL vsync interval whenever it is applied. */
void snesrecomp_android_note_emulated_frame(void);
void snesrecomp_android_note_skipped_present(void);
void snesrecomp_android_note_vsync_interval(int interval);

/* ── Present filter / GLSL shader selection (drawer Display rows) ──────
 * Callable from any thread (JNI/UI); requests are queued under a mutex
 * and consumed on the emulation thread in snesrecomp_android_commands().
 * Do not mix these with the legacy snesrecomp_android_filter() above:
 * when both arrive, the new API wins. */
void snesrecomp_android_present_filter(int filter); /* 0=nearest 1=linear */
void snesrecomp_android_present_shader_path(const char *path,
    const char *name, int kind); /* enum AndroidShaderKind; path may be
                                    NULL/empty for none/sharp-cleanroom */
void snesrecomp_android_shader_param(const char *id, float value);
void snesrecomp_android_shader_params_reset(void);

/* Emulation-thread state for the present path in host_main.c. */
int snesrecomp_android_present_filter_value(void); /* 0 nearest 1 linear */
int snesrecomp_android_shader_kind_value(void);    /* AndroidShaderKind */
/* True when the host should attempt preset rendering this frame. False
 * for none/sharp, and for a Sharp-named preset that already failed to
 * load/render (the clean-room prescale is the fallback then, not the
 * previous shader). */
bool snesrecomp_android_glsl_should_attempt(void);
/* True when the selected preset is Sharp-named but not rendering, so the
 * clean-room sharp prescale is the effective present path. */
bool snesrecomp_android_sharp_fallback_active(void);
/* Clean-room sharp parameters sent through the param API: prescale cap
 * (0 = unset) and whether sharpness was sent (ignored, see DIAG). */
int snesrecomp_android_sharp_prescale_max(void);
bool snesrecomp_android_sharpness_sent(void);
/* Snapshot runtime diagnostics + parameter list for the UI thread.
 * Emulation thread only; called after present/param changes. */
void snesrecomp_android_refresh_shader_diagnostics(void);
/* Loaded preset's parameter list snapshot (runtime is source of truth).
 * Any thread. Returns count / false when index is out of range. */
int snesrecomp_android_shader_param_count(void);
bool snesrecomp_android_shader_param_info(int index, char *id, int id_size,
    char *label, int label_size, float *default_value, float *min_value,
    float *max_value, float *step, float *value);
