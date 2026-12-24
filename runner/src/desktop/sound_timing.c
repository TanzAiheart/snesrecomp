/* Sound timing readout. Follows one effect at a time from the button to the
 * speaker, on one clock:
 *   press   the last button press before the request
 *   ask     the frame in which the game asked for the effect
 *   app     the block holding the voice's first sample left the app
 *   heard   app + the measured delay of the system's output
 * docs/SOUND_TIMING.md */
#include "sound_timing.h"

#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

#include "common_rtl.h"
#include "desktop/sdl_compat.h"
#include "snes/dsp.h"
#include "snes_hud.h"
#include "snes_overlay_draw.h"

enum { kNone, kAsked, kStarted, kOut };
#define PRESS_MAX_MS 1000   /* an older press did not cause the effect */
#define START_MAX_MS 400   /* no voice started: not an effect (an upload) */

static _Atomic bool s_on;
static _Atomic uint64_t s_press;
static char s_output[24];
static int s_hud = -1;
/* Guarded by the APU lock: shared with the audio thread. */
static int s_stage;
static uint32_t s_sample;
static uint64_t s_ask, s_out;
static uint32_t s_counts[8];

static unsigned s_effect, s_last;
static uint8_t s_voices;
static uint64_t s_pressed;
static struct Times { double game, app, device, total; } s_shown, s_sum;
static unsigned s_measured;
static int s_flash_ask;
static bool s_panel;       /* the panel has an effect to show */
static uint64_t s_heard;   /* when the shown effect is heard; 0 = done */

static uint64_t Now(void) { return (uint64_t)SDL_GetTicks(); }

bool SoundTimingEnabled(void) { return atomic_load(&s_on); }
void SoundTimingPress(void) { if (atomic_load(&s_on)) atomic_store(&s_press, Now()); }
void SoundTimingSetOutput(const char *name) { snprintf(s_output, sizeof s_output, "%s", name ? name : ""); }

static void Finish(uint64_t out) {
  const double device = SoundTimingDeviceDelay();
  struct Times t = { s_pressed ? (double)(s_ask - s_pressed) : -1, (double)(out - s_ask), device, 0 };
  t.total = (s_pressed ? t.game : 0) + t.app + (device > 0 ? device : 0);
  /* A landing would replace its jump at once: the panel keeps to the effects
   * a button caused. The log has them all. */
  if (s_pressed) { s_shown = t; s_panel = true; }
  s_heard = out + (uint64_t)(device > 0 ? device : 0);
  ++s_measured;
  s_sum.app += t.app;
  fprintf(stderr, "[sound] effect %04x: button to game %.0f ms, game to app %.0f ms, "
          "app to %s %.0f ms (%s), total %.0f ms; average game to app %.0f ms over %u\n",
          s_effect, t.game, t.app, s_output[0] ? s_output : "output", device,
          SoundTimingDevicePath(), t.total, s_sum.app / s_measured, s_measured);
  fflush(stderr);
}

void SoundTimingFrame(unsigned effect, uint8_t voices) {
  if (!atomic_load(&s_on)) return;
  const uint64_t now = Now();
  RtlApuLock();
  if (s_stage == kAsked) {
    for (int v = 0; v < 8 && s_stage == kAsked; v++)
      if ((s_voices >> v & 1) && g_dsp_key_on_count[v] != s_counts[v]) {
        s_sample = g_dsp_key_on_sample[v];
        s_stage = kStarted;
      }
    if (s_stage == kAsked && now - s_ask > START_MAX_MS) s_stage = kNone;
  }
  const int stage = s_stage;
  const uint64_t out = s_out;
  if (stage == kOut || (stage == kStarted && now - s_ask > 2000)) s_stage = kNone;
  /* The request stands for one frame; the driver may see the same number in
   * two frames in a row only as one. */
  const bool asked = effect && effect != s_last && s_stage == kNone;
  if (asked) {
    memcpy(s_counts, g_dsp_key_on_count, sizeof s_counts);
    s_stage = kAsked;
  }
  RtlApuUnlock();
  s_last = effect;
  if (stage == kOut) Finish(out);
  if (asked) {
    const uint64_t press = atomic_exchange(&s_press, 0); /* one effect per press */
    s_ask = now;
    s_effect = effect;
    s_voices = voices;
    s_pressed = press && now - press <= PRESS_MAX_MS ? press : 0;
    s_flash_ask = 6;
  }
}

void SoundTimingDelivered(uint32_t played, uint32_t natives) {
  if (!atomic_load(&s_on) || s_stage != kStarted) return;
  const int32_t after = (int32_t)(played - s_sample); /* natives from the voice's start to the end */
  if (after < 0) return;
  /* The block's start leaves now, the voice as far behind it as it lies in. */
  s_out = Now() + ((uint32_t)after < natives ? (natives - (uint32_t)after) / 32 : 0);
  s_stage = kOut;
}

static void Line(uint32_t *px, int stride, int h, int x, int y, const char *label, double ms) {
  char t[32], v[12];
  if (ms < 0) snprintf(v, sizeof v, "  ?");
  else snprintf(v, sizeof v, "%3.0f", ms);
  snprintf(t, sizeof t, "%-13s%s MS", label, v);
  snes_ovl_draw_text(px, stride, h, x, y, t, 0xffffffffu, 2);
}

static int Draw(uint32_t *px, int stride, int w, int h) {
  if (!atomic_load(&s_on)) return 0;
  enum { kW = 312, kH = 122 };
  const int x = (w - kW) / 2, y = 6;
  snes_ovl_fill_rect(px, stride, h, x, y, kW, kH, 0xd0101622u);
  if (!s_panel) {
    snes_ovl_draw_text(px, stride, h, x + 8, y + 8, "SOUND TIMING", 0xfffcd34du, 2);
    snes_ovl_draw_text(px, stride, h, x + 8, y + 34, "JUMP TO MEASURE", 0xffffffffu, 2);
  } else {
    char t[40];
    Line(px, stride, h, x + 8, y + 6, "BUTTON-GAME", s_shown.game);
    Line(px, stride, h, x + 8, y + 28, "GAME-APP", s_shown.app);
    Line(px, stride, h, x + 8, y + 50, "APP-HEARD", s_shown.device);
    Line(px, stride, h, x + 8, y + 72, "TOTAL", s_shown.total);
    snprintf(t, sizeof t, "%.12s %s", s_output, SoundTimingDevicePath());
    snes_ovl_draw_text(px, stride, h, x + 8, y + 98, t, 0xfffcd34du, 2);
  }
  /* White: the game asks for the sound. Green: it should be heard now. */
  if (s_flash_ask > 0) {
    s_flash_ask--;
    snes_ovl_fill_rect(px, stride, h, x - 48, y, 40, 40, 0xffffffffu);
  }
  const uint64_t now = Now();
  if (s_heard && now >= s_heard) {
    if (now - s_heard < 100) snes_ovl_fill_rect(px, stride, h, x + kW + 8, y, 40, 40, 0xff22c55eu);
    else s_heard = 0;
  }
  return 1;
}

void SoundTimingSetEnabled(bool on) {
  if (on == atomic_load(&s_on)) return;
  if (on) {
    RtlApuLock();
    s_stage = kNone;
    RtlApuUnlock();
    memset(&s_shown, 0, sizeof s_shown);
    memset(&s_sum, 0, sizeof s_sum);
    s_measured = 0;
    s_panel = false;
    s_last = 0;
    s_flash_ask = 0;
    s_heard = 0;
    if (s_hud < 0) s_hud = snes_hud_register_draw(Draw);
  }
  if (s_hud >= 0) snes_hud_set_visible(s_hud, on);
  atomic_store(&s_on, on);
}

double SoundTimingDeviceDelay(void) {
#if SNESRECOMP_SDL3
  return SDL_GetFloatProperty(SDL_GetGlobalProperties(), "snesrecomp.audio.delay_ms", -1.0f);
#else
  return -1;
#endif
}
const char *SoundTimingDevicePath(void) {
#if SNESRECOMP_SDL3
  const Sint64 path = SDL_GetNumberProperty(SDL_GetGlobalProperties(), "snesrecomp.audio.path", 0);
  return path == 1 ? "FAST" : path == 2 ? "SLOW" : "";
#else
  return "";
#endif
}
