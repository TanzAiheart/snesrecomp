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
                               * or kSnesAndroidScreen_Wide */
  kSnesAndroid_Shader,      /* text = preset path, "" = none */
  kSnesAndroid_SoundTiming, /* value = 0 or 1, text = the output's name */
  kSnesAndroid_AudioOutput, /* the sound moved; text = the new output's name */
  kSnesAndroid_Music,       /* value = 1: recordings (MSU-1), 0: the game's own */
  kSnesAndroid_Mode7        /* Mode 7 scenes, value = map | sky << 4 | sprites << 8.
                             * map: 0 native, 1 at the screen's resolution, 2..5 with
                             * the art in the file `text` (3 soft, 4 softer, 5 softest).
                             * sky (rows under a 2x2 mosaic): 0, 1 or 2 the same way;
                             * 3, 4, 5: 1 with light, medium or strong beams.
                             * sprites: 0 native, 1 rounded corners, 2 with the art */
} SnesAndroidCommand;
enum { kSnesAndroidScreen_Wide = 3 };  /* the port's own wide picture */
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
