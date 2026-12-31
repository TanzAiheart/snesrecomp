/* See snes_rumble.h. */
#include "snes_rumble.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef SNES_RUMBLE_TEST
#include "common_rtl.h"
#include "sdl_compat.h"
#endif

enum { kPulses = 4, kRequests = 8, kRecent = 32 };
typedef struct { uint16_t low, high; int frames; } Pulse;
typedef struct { unsigned frame; uint8_t id, param, on; } Seen;

static const SnesRumbleEffect *s_table;
static SnesRumbleBackend s_backend;
static volatile int s_level = kSnesRumble_Standard;   /* the menu's thread sets these */
static volatile unsigned s_events = 0xFF;
static Pulse s_pulses[kPulses];
static uint16_t s_sent_low, s_sent_high;
static uint8_t s_ids[kRequests], s_params[kRequests];
static int s_count;
static unsigned s_frame, s_seen_count;
static Seen s_seen[kRecent];
static const int kPercent[kSnesRumbleLevels] = { 0, 40, 70, 100 };

#if defined(SNES_RUMBLE_TEST)
#define DefaultBackend s_backend
#elif defined(__ANDROID__)
void snesrecomp_android_rumble(uint16_t low, uint16_t high, int duration_ms);  /* android_app.c */
#define DefaultBackend snesrecomp_android_rumble
#else
static void DefaultBackend(uint16_t low, uint16_t high, int duration_ms) {
#if SNESRECOMP_SDL3
  int count = 0;
  SDL_JoystickID *ids = SDL_GetGamepads(&count);
  for (int i = 0; ids && i < count; i++) {
    SDL_Gamepad *pad = SDL_GetGamepadFromID(ids[i]);
    if (pad) SDL_RumbleGamepad(pad, low, high, (Uint32)(duration_ms > 0 ? duration_ms + 50 : 0));
  }
  SDL_free(ids);
#else
  for (int i = 0; i < SDL_NumJoysticks(); i++) {
    SDL_GameController *pad = SDL_GameControllerFromInstanceID(SDL_JoystickGetDeviceInstanceID(i));
    if (pad) SDL_GameControllerRumble(pad, low, high, (Uint32)(duration_ms > 0 ? duration_ms + 50 : 0));
  }
#endif
}
#endif

static void Send(uint16_t low, uint16_t high, int ms) {
  (s_backend ? s_backend : DefaultBackend)(low, high, ms);
}
static uint16_t Scale(uint16_t v) { return (uint16_t)((uint32_t)v * kPercent[s_level] / 100); }

void SnesRumbleSetBackend(SnesRumbleBackend backend) { s_backend = backend; }
void SnesRumbleStart(const SnesRumbleEffect *table) { s_table = table; SnesRumbleStop(); }

void SnesRumbleStop(void) {
  memset(s_pulses, 0, sizeof s_pulses);
  s_count = 0;
  if (s_sent_low || s_sent_high) Send(0, 0, 0);
  s_sent_low = s_sent_high = 0;
}

void SnesRumbleRequest(uint8_t effect, uint8_t param) {
  if (!s_table || RtlSpeculativeFrame() || s_count >= kRequests) return;
  s_ids[s_count] = effect;
  s_params[s_count++] = param;
}

void SnesRumbleTick(void) {
  static int log = -1;
  if (log < 0) { const char *e = getenv("SNES_RUMBLE_LOG"); log = e && *e && *e != '0'; }
  s_frame++;
  for (int i = 0; i < s_count; i++) {
    const SnesRumbleEffect *e = &s_table[s_ids[i]];
    const int on = e->frames && (s_events & e->event) && s_level != kSnesRumble_Off;
    if (log)
      fprintf(stderr, "[rumble] f=%u effect=%02X param=%02X %s %s\n", s_frame, s_ids[i], s_params[i],
              on ? "RUMBLE" : "ignored", e->name ? e->name : "(not in the table)");
    s_seen[s_seen_count++ % kRecent] = (Seen){ s_frame, s_ids[i], s_params[i], (uint8_t)on };
    if (!on) continue;
    int slot = 0;   /* a free one, else the one that ends first */
    for (int k = 1; k < kPulses; k++) if (s_pulses[k].frames < s_pulses[slot].frames) slot = k;
    s_pulses[slot] = (Pulse){ Scale(e->low), Scale(e->high), e->frames };
  }
  s_count = 0;
  uint16_t low = 0, high = 0;
  int frames = 0;
  for (int i = 0; i < kPulses; i++) {
    Pulse *p = &s_pulses[i];
    if (p->frames <= 0) continue;
    if (p->low > low) low = p->low;
    if (p->high > high) high = p->high;
    if (p->frames > frames) frames = p->frames;
    p->frames--;
  }
  if (low == s_sent_low && high == s_sent_high) return;
  s_sent_low = low;
  s_sent_high = high;
  Send(low, high, frames * 1000 / 60);
}

void SnesRumbleSetLevel(int level) {
  s_level = level >= 0 && level < kSnesRumbleLevels ? level : kSnesRumble_Standard;
}
void SnesRumbleSetEvents(unsigned mask) { s_events = mask & 0xFF; }
void SnesRumblePreview(void) {
  if (s_level != kSnesRumble_Off) Send(Scale(0xC000), Scale(0x8000), 180);
}

int SnesRumbleRecent(char *buf, int size) {
  int n = 0, count = s_seen_count < kRecent ? (int)s_seen_count : kRecent;
  if (size > 0) buf[0] = 0;
  for (int k = 0; k < count && n < size; k++) {
    const Seen *r = &s_seen[(s_seen_count - 1 - k) % kRecent];
    n += snprintf(buf + n, size - n, "f%-7u effect %02X  %-8s %s\n", r->frame, r->id,
                  r->on ? "RUMBLE" : "ignored", s_table[r->id].name ? s_table[r->id].name : "(not in the table)");
  }
  return n < size ? n : size - 1;
}
