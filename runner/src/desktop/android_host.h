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
typedef enum SnesAndroidCommand {
  kSnesAndroid_SaveState,   /* value = slot */
  kSnesAndroid_LoadState,   /* value = slot */
  kSnesAndroid_Reset,       /* console reset */
  kSnesAndroid_OpenRewind,  /* the filmstrip; opens once the game is unpaused */
  kSnesAndroid_RewindHistory, /* value = seconds kept, 0 = off */
  kSnesAndroid_Speed,       /* value = 1 (normal) or the multiple */
  kSnesAndroid_Volume,      /* value = 0..100 */
  kSnesAndroid_ShowFps,     /* value = 0 or 1 */
  kSnesAndroid_Screen,      /* value = SnesDisplayAspect, or -1 = stretched */
  kSnesAndroid_Shader       /* text = preset path, "" = none */
} SnesAndroidCommand;
typedef struct SnesAndroidRequest {
  int sequence, command, value;
  char text[256];
} SnesAndroidRequest;
/* The request's sequence number (1, 2, ...), or 0 when the queue is full or
 * the text is too long. */
int snesrecomp_android_post(int command, int value, const char *text);
/* -1 = still waiting (or older than the last 64), 0 = failed, 1 = done. */
int snesrecomp_android_result(int sequence);
bool snesrecomp_android_take(SnesAndroidRequest *out);
void snesrecomp_android_finish(int sequence, bool ok);
/* A pause or a return to the launcher is waiting: a modal panel must close. */
bool snesrecomp_android_leaving(void);
