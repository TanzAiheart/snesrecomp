/* The rumble table, its merge, levels and events, without SDL or a game. */
#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
static bool s_speculative;
static bool RtlSpeculativeFrame(void) { return s_speculative; }
#define SNES_RUMBLE_TEST 1
#include "snes_rumble.c"

static int s_calls, s_low, s_high, s_ms;
static void Backend(uint16_t low, uint16_t high, int ms) { s_calls++; s_low = low; s_high = high; s_ms = ms; }

int main(void) {
  static const SnesRumbleEffect table[256] = {
    [5] = { 1, 0x8000, 0x4000, 3, "hit" }, [6] = { 2, 0xFFFF, 0, 2, "boom" } };
  SnesRumbleSetBackend(Backend);
  SnesRumbleRequest(5, 0); SnesRumbleTick();
  assert(s_calls == 0);                                   /* no table yet */
  SnesRumbleStart(table);
  SnesRumbleSetLevel(kSnesRumble_Strong);
  SnesRumbleRequest(5, 0); SnesRumbleTick();
  assert(s_calls == 1 && s_low == 0x8000 && s_high == 0x4000 && s_ms == 50);
  SnesRumbleRequest(6, 0); SnesRumbleTick();              /* the strongest of both */
  assert(s_calls == 2 && s_low == 0xFFFF && s_high == 0x4000);
  for (int i = 0; i < 5; i++) SnesRumbleTick();
  assert(s_low == 0 && s_high == 0);
  int calls = s_calls;
  SnesRumbleSetEvents(1);
  SnesRumbleRequest(6, 0); SnesRumbleTick();              /* its event is off */
  s_speculative = true; SnesRumbleRequest(5, 0); s_speculative = false; SnesRumbleTick();
  SnesRumbleSetLevel(kSnesRumble_Off);
  SnesRumbleRequest(5, 0); SnesRumbleTick();
  assert(s_calls == calls);
  SnesRumbleSetLevel(kSnesRumble_Soft);
  SnesRumbleRequest(5, 0); SnesRumbleTick();
  assert(s_low == 0x8000 * 40 / 100);
  SnesRumbleStop();
  assert(s_low == 0 && s_ms == 0);
  char text[256];
  SnesRumbleRecent(text, sizeof text);
  assert(strstr(text, "RUMBLE") && strstr(text, "hit"));
  puts("snes_rumble_test: ok");
  return 0;
}
