#pragma once
#include <stdbool.h>
#include <stdint.h>
void snesrecomp_android_input(uint32_t buttons);
void snesrecomp_android_pause(int paused);
void snesrecomp_android_quit(void);
void snesrecomp_android_slot(int save);
uint32_t snesrecomp_android_buttons(void);
int snesrecomp_android_commands(bool *running, uint8_t *paused);

/* Requests from an in-app menu. The UI thread posts; the emulation thread runs
 * them in order at the top of its loop, also while paused. */
typedef enum SnesAndroidCommand { /* GameMenu.java has the same numbers; those left
                                   * out are the full menu's (docs/APP_MENU.md) */
  kSnesAndroid_SaveState = 0, /* value = slot */
  kSnesAndroid_LoadState = 1, /* value = slot */
  kSnesAndroid_Reset = 2,     /* console reset */
  kSnesAndroid_Volume = 4,    /* value = 0..100 */
  kSnesAndroid_ShowFps = 5,   /* value = 0 or 1 */
  kSnesAndroid_Screen = 6,    /* value = SnesDisplayAspect, -1 = stretched, or: */
  kSnesAndroid_Shader = 7,    /* text = GLSL preset, "" = none */
  kSnesAndroid_ClockSkip = 40 /* value = seconds forward, 0 = back to real time */
} SnesAndroidCommand;
enum { kSnesAndroidScreen_Wide = 3, kSnesAndroidScreen_WideFill = 4 };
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
