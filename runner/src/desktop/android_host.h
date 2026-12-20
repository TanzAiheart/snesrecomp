#pragma once
#include <stdbool.h>
#include <stdint.h>
void snesrecomp_android_input(uint32_t buttons);
void snesrecomp_android_pause(int paused);
void snesrecomp_android_quit(void);
void snesrecomp_android_slot(int save);
void snesrecomp_android_aspect(int aspect); /* 0=4:3 1=8:7 2=1:1 */
void snesrecomp_android_filter(int filter); /* enum SnesVideoFilter */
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
