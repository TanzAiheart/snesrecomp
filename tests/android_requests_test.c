/* The app menu's request queue: order, limits and results (android_host.c).
 *   cc -Irunner/src -Irunner/src/desktop tests/android_requests_test.c -lpthread */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../runner/src/desktop/android_host.c"

int RtlWriteSram(void) { return 1; }
void RtlSaveLoad(int cmd, int slot) { (void)cmd; (void)slot; }

int main(void) {
  SnesAndroidRequest r;
  assert(!snesrecomp_android_take(&r));
  assert(snesrecomp_android_result(0) == 0);

  const int a = snesrecomp_android_post(kSnesAndroid_SaveState, 12, NULL);
  const int b = snesrecomp_android_post(kSnesAndroid_LoadState, 3, "text");
  assert(a > 0 && b == a + 1);
  assert(snesrecomp_android_result(a) == -1);
  assert(snesrecomp_android_take(&r) && r.sequence == a && r.command == 0 && r.value == 12 && !r.text[0]);
  snesrecomp_android_finish(a, true);
  assert(snesrecomp_android_take(&r) && r.sequence == b && r.command == 1 && !strcmp(r.text, "text"));
  snesrecomp_android_finish(b, false);
  assert(snesrecomp_android_result(a) == 1 && snesrecomp_android_result(b) == 0);

  char text[257];
  memset(text, 'x', 256); text[256] = 0;
  assert(snesrecomp_android_post(0, 0, text) == 0);     /* too long */
  int posted = 0;
  while (snesrecomp_android_post(0, posted, NULL)) ++posted;
  assert(posted == ANDROID_QUEUE);                      /* full, not overwritten */
  for (int i = 0; i < posted; i++) {
    assert(snesrecomp_android_take(&r) && r.value == i);
    snesrecomp_android_finish(r.sequence, true);
  }
  assert(!snesrecomp_android_take(&r));
  puts("android_requests_test: ok");
  return 0;
}
