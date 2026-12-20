#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "android_glsl.h"
void snesrecomp_android_input(uint32_t buttons);
void snesrecomp_android_pause(int paused);
void snesrecomp_android_quit(void);
void snesrecomp_android_slot(int save);
void snesrecomp_android_aspect(int aspect); /* 0=4:3 1=8:7 2=1:1 */
void snesrecomp_android_filter(int filter); /* enum SnesVideoFilter */
void snesrecomp_android_slot_index(int save,int slot); /* save-state slot 0..9 */
void snesrecomp_android_integer_scaling(int on);
void snesrecomp_android_screen_percent(int percent); /* 50..100 present size */
int snesrecomp_android_screen_percent_value(void);
void snesrecomp_android_volume(int percent); /* 0..100 mixer level */
void snesrecomp_android_speed(int multiplier); /* 1..3 fast-forward */
int snesrecomp_android_speed_value(void);
void snesrecomp_android_reset(void); /* console reset */
void snesrecomp_android_reload_sram(void); /* re-read save.srm + reset (SRAM import) */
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
