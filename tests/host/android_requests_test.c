/* The app menu's request queue (android_host.c): order, limits, results. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../../runner/src/desktop/android_host.h"

static int sram_writes;
void RtlWriteSram(void) { sram_writes++; }
void RtlSaveLoad(int cmd, int slot) { (void)cmd; (void)slot; }

int main(void) {
  SnesAndroidRequest r;
  char longtext[256];
  assert(!snesrecomp_android_take(&r));
  assert(snesrecomp_android_result(0) == 0);   /* a refused post counts as failed */
  memset(longtext, 'x', sizeof longtext - 1); longtext[255] = 0;
  assert(snesrecomp_android_post(kSnesAndroid_SaveState, 3, NULL) == 1);
  assert(snesrecomp_android_post(kSnesAndroid_LoadState, 4, longtext) == 2);
  assert(snesrecomp_android_result(1) == -1);
  assert(snesrecomp_android_take(&r) && r.sequence == 1 && r.command == 0 && r.value == 3 && !r.text[0]);
  snesrecomp_android_finish(1, true);
  assert(snesrecomp_android_take(&r) && r.sequence == 2 && r.value == 4 && !strcmp(r.text, longtext));
  snesrecomp_android_finish(2, false);
  assert(snesrecomp_android_result(1) == 1 && snesrecomp_android_result(2) == 0);
  for (int i = 0; i < 32; i++) assert(snesrecomp_android_post(kSnesAndroid_Volume, i, NULL) == 3 + i);
  assert(snesrecomp_android_post(kSnesAndroid_Volume, 99, NULL) == 0);   /* full */
  for (int i = 0; i < 32; i++) assert(snesrecomp_android_take(&r) && r.value == i);
  char toolong[257]; memset(toolong, 'x', 256); toolong[256] = 0;
  assert(snesrecomp_android_post(0, 0, toolong) == 0);
  bool running = true; uint8_t paused = 0;
  snesrecomp_android_pause(1);
  assert(!snesrecomp_android_commands(&running, &paused) && paused && running);
  assert(sram_writes == 1);   /* a pause writes the battery save */
  snesrecomp_android_pause(0); snesrecomp_android_quit();
  snesrecomp_android_commands(&running, &paused);
  assert(!paused && !running);
  puts("android_requests_test: ok");
  return 0;
}
