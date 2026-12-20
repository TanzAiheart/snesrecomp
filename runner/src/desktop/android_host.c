/* Android UI thread requests are consumed only on the emulation thread. */
#include "android_host.h"
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "common_rtl.h"
#include "desktop/config.h"
static _Atomic uint32_t buttons;
static _Atomic int pause_request = -1, quit_request, slot_request = -1, aspect_request = -1, filter_request = -1;
void snesrecomp_android_input(uint32_t value) { atomic_store(&buttons,value & 0xfff); }
void snesrecomp_android_pause(int value) {
  atomic_store(&buttons,0); atomic_store(&pause_request,!!value);
}
void snesrecomp_android_quit(void) {
  atomic_store(&buttons,0); atomic_store(&quit_request,1);
}
void snesrecomp_android_slot(int save) { atomic_store(&slot_request,!!save); }
void snesrecomp_android_aspect(int aspect) { atomic_store(&aspect_request, aspect); }
void snesrecomp_android_filter(int filter) { atomic_store(&filter_request, filter); }
uint32_t snesrecomp_android_buttons(void) { return atomic_load(&buttons); }
int snesrecomp_android_commands(bool *running,uint8_t *paused) {
  int pause=atomic_exchange(&pause_request,-1);
  if(pause>=0) *paused=(uint8_t)pause;
  /* Android may kill a backgrounded app without warning, and the host only
   * writes the battery save on a clean exit, so write it whenever the
   * activity leaves the foreground. */
  if(pause==1) RtlWriteSram();
  if(atomic_load(&quit_request)) { *running=false; return 0; }
  int aspect=atomic_exchange(&aspect_request,-1);
  if(aspect>=0) g_config.display_aspect=(uint8)SnesDisplayAspect_Clamp(aspect);
  int filter=atomic_exchange(&filter_request,-1);
  if(filter>=0&&filter<kSnesVideoFilter_Count) g_config.video_filter=(uint8)filter;
  int slot=atomic_exchange(&slot_request,-1);
  if(slot>=0) RtlSaveLoad(slot ? kSaveLoad_Save : kSaveLoad_Load,0);
  return slot==0;
}

/* ── Present diagnostics ─────────────────────────────────────────────── */
static _Atomic int diag_valid, diag_out_w, diag_out_h;
static _Atomic int diag_px, diag_py, diag_pw, diag_ph;
static _Atomic int diag_tex_w, diag_tex_h, diag_src_w, diag_src_h;
static _Atomic int diag_aspect, diag_integer, diag_ignore, diag_linear;
static _Atomic int diag_filter, diag_prescale_x, diag_prescale_y;
static _Atomic int diag_filter, diag_prescale_x, diag_prescale_y;
static _Atomic int diag_refresh_x100, diag_fps_x10;
static _Atomic long diag_presents;
static char diag_renderer[64] = "unknown";
static double diag_window_start; static long diag_window_count;
static double diag_now(void){
  struct timespec ts; clock_gettime(CLOCK_MONOTONIC,&ts);
  return ts.tv_sec + ts.tv_nsec/1e9;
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
int snesrecomp_android_diagnostics(char *buf,int buf_size){
  if(!buf||buf_size<=0) return 0;
  if(!atomic_load(&diag_valid))
    return snprintf(buf,buf_size,"native present: no frame presented yet\n");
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
  return snprintf(buf,buf_size,
    "renderer: %s (SDL GLES present path)\n"
    "SDL render output (viewport): %dx%d\n"
    "present rect (dst): x=%d y=%d w=%d h=%d\n"
    "present aspect: %.4f (w/h)\n"
    "frame texture: %dx%d\n"
    "source frame: %dx%d\n"
    "DisplayAspect mode: %s (index %d)\n"
    "pixel aspect PAR: %d:%d (%.4f)\n"
    "scale x: %.3f  scale y: %.3f\n"
    "integer scaling: %s  ignore aspect: %s  linear filter: %s\n"
    "video filter: %s (index %d)  prescale: %dx%d\n"
    "display refresh (SDL): %.2f Hz\n"
    "present fps (native, 1s window): %.1f  presents total: %ld\n",
    diag_renderer, ow,oh, px,py,pw,ph, present_aspect, tw,th, sw,sh,
    SnesDisplayAspect_Name(aspect), aspect, par_n,par_d,(double)par_n/par_d,
    scale_x, scale_y,
    atomic_load(&diag_integer)?"on":"off",
    atomic_load(&diag_ignore)?"on":"off",
    atomic_load(&diag_linear)?"on":"off",
    SnesVideoFilter_Name(atomic_load(&diag_filter)), atomic_load(&diag_filter),
    atomic_load(&diag_prescale_x), atomic_load(&diag_prescale_y),
    atomic_load(&diag_refresh_x100)/100.0,
    atomic_load(&diag_fps_x10)/10.0,
    atomic_load(&diag_presents));
}
