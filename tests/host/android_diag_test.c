/* Diagnostics append truncation markers. Pure header logic; build:
 *   cc -std=c11 -Irunner/src tests/host/android_diag_test.c -o /tmp/d
 */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "desktop/android_diag_append.h"

int main(void) {
  char buf[128];
  int used = 0;
  used = android_diag_appendf(buf, sizeof buf, used, "line %d\n", 1);
  used = android_diag_append(buf, sizeof buf, used, "second\n");
  assert(used == (int)strlen(buf));
  assert(strcmp(buf, "line 1\nsecond\n") == 0);
  assert(strstr(buf, "truncated") == NULL);

  /* A long section (shader params / rumble events) that overflows
   * must end with the explicit marker, NUL-terminated, in bounds. */
  char big[4096];
  memset(big, 'x', sizeof big - 1);
  big[sizeof big - 1] = 0;
  used = android_diag_append(buf, sizeof buf, used, big);
  assert(used == (int)sizeof buf - 1);
  assert(buf[used] == 0);
  assert(strstr(buf, ANDROID_DIAG_TRUNCATED_MARKER) != NULL);
  assert(strcmp(buf + used - (int)strlen(ANDROID_DIAG_TRUNCATED_MARKER),
                ANDROID_DIAG_TRUNCATED_MARKER) == 0);

  /* Appending to an already-full buffer keeps the marker. */
  used = android_diag_appendf(buf, sizeof buf, used, "more\n");
  assert(used == (int)sizeof buf - 1);
  assert(strstr(buf, ANDROID_DIAG_TRUNCATED_MARKER) != NULL);

  /* Exact fit is not truncation. */
  char exact[8];
  used = android_diag_append(exact, sizeof exact, 0, "1234567");
  assert(used == 7 && strcmp(exact, "1234567") == 0);

  /* One byte over is truncation, marked. */
  char over[64];
  char filler[65];
  memset(filler, 'y', 64);
  filler[64] = 0;
  used = android_diag_append(over, sizeof over, 0, filler);
  assert(used == (int)sizeof over - 1);
  assert(strstr(over, ANDROID_DIAG_TRUNCATED_MARKER) != NULL);

  /* Degenerate buffers never write out of bounds. */
  char tiny[4] = "abc";
  used = android_diag_append(tiny, sizeof tiny, 0, "long text here");
  assert(used == 3 && tiny[3] == 0);
  assert(android_diag_append(NULL, 0, 0, "x") == 0);
  assert(android_diag_appendf(buf, 0, 0, "x") == 0);

  printf("android_diag_test: ok\n");
  return 0;
}
