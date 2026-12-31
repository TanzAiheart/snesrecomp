#pragma once
#include <stdbool.h>
#include <stdint.h>
void snesrecomp_android_input(uint32_t buttons);
void snesrecomp_android_pause(int paused);
void snesrecomp_android_quit(void);
void snesrecomp_android_slot(int save);
uint32_t snesrecomp_android_buttons(void);
int snesrecomp_android_commands(bool *running, uint8_t *paused);

/* ── Requests from an in-app menu ─────────────────────────────────────────
 * The UI thread posts; the emulation thread runs them in order at the top of
 * its loop, also while paused, so a picture change shows behind the menu. */
typedef enum SnesAndroidCommand { /* GameMenu.java has the same numbers */
  kSnesAndroid_SaveState,   /* value = slot */
  kSnesAndroid_LoadState,   /* value = slot */
  kSnesAndroid_Reset,       /* console reset */
  kSnesAndroid_Speed,       /* value = 1 (normal) or the multiple */
  kSnesAndroid_Volume,      /* value = 0..100 */
  kSnesAndroid_ShowFps,     /* value = 0 or 1 */
  kSnesAndroid_Screen,      /* value = SnesDisplayAspect, -1 = stretched,
                               * or kSnesAndroidScreen_Wide or _Full */
  kSnesAndroid_Shader,      /* text = preset path, "" = none */
  kSnesAndroid_SoundTiming, /* value = 0 or 1, text = the output's name */
  kSnesAndroid_AudioOutput, /* the sound moved; text = the new output's name */
  kSnesAndroid_Music,       /* value = 1: recordings (MSU-1), 0: the game's own */
  kSnesAndroid_ClockSkip = 40, /* the cartridge's clock: value = seconds forward, 0 = back to real time */
  kSnesAndroid_FastTransitions = 41, /* value = 0 or 1: skip black, silent frames */
  kSnesAndroid_Mode7 = 11   /* Mode 7 scenes: 0 = as the console draws them, or a look of
                             * the pack in the file `text`. The pack's menu has the
                             * values (docs/GPU_HD_MODE7.md): bits 0-3 map, 4-7 the art's
                             * soft variant, 8-11 sky, 12-15 sprites (see SnesHdLook),
                             * 16 light, 17 use the art, 20-27 beams */
} SnesAndroidCommand;
/* The port's own wide picture: 16:9, or as wide as the screen. */
enum { kSnesAndroidScreen_Wide = 3, kSnesAndroidScreen_Full = 4 };
typedef struct SnesAndroidRequest {
  int sequence, command, value;
  char text[256];
} SnesAndroidRequest;
/* The request's sequence number (1, 2, ...), or 0 when the queue is full or
 * the text is too long. */
/* The cartridge clock (RtlCartClockNow), for the UI thread. */
void snesrecomp_android_set_clock(int64_t seconds);
int64_t snesrecomp_android_clock(void);
int snesrecomp_android_post(int command, int value, const char *text);
/* -1 = still waiting (or older than the last 64), 0 = failed, 1 = done. */
int snesrecomp_android_result(int sequence);
bool snesrecomp_android_take(SnesAndroidRequest *out);
void snesrecomp_android_finish(int sequence, bool ok);
