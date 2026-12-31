/* Rumble from a game's own sound effects (docs/RUMBLE.md).
 *
 * The title finds the routine every sound request passes through, hooks it,
 * and calls SnesRumbleRequest with the effect's number. A table says which
 * numbers shake the pad, how hard and how long. Pulses are merged once per
 * emulated frame and handed to a backend: on Android the framework's own (a
 * controller's motors, else the device's), on a PC the first SDL gamepads.
 * Nothing here reads or changes guest state. SNES_RUMBLE_LOG=1 logs requests. */
#ifndef SNES_RUMBLE_H
#define SNES_RUMBLE_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

enum { kSnesRumble_Off, kSnesRumble_Soft, kSnesRumble_Standard, kSnesRumble_Strong, kSnesRumbleLevels };

typedef struct SnesRumbleEffect {
  uint8_t event;        /* one bit: which of the title's events (GameMenu.Host.rumbleEvents) it is */
  uint16_t low, high;   /* motor strengths at Strong */
  uint8_t frames;       /* length; 0 = this effect never rumbles */
  const char *name;     /* for the log */
} SnesRumbleEffect;

typedef void (*SnesRumbleBackend)(uint16_t low, uint16_t high, int duration_ms);

/* table: 256 effects by number; it must stay. */
void SnesRumbleStart(const SnesRumbleEffect *table);
void SnesRumbleRequest(uint8_t effect, uint8_t param);  /* emulation thread; ignored in speculative frames */
void SnesRumbleTick(void);                              /* once per emulated frame */
void SnesRumbleStop(void);                              /* now: pause, reset, shutdown */
void SnesRumbleSetLevel(int level);
void SnesRumbleSetEvents(unsigned mask);
void SnesRumblePreview(void);                           /* a test pulse; also while paused */
void SnesRumbleSetBackend(SnesRumbleBackend backend);   /* NULL = the framework's own */
/* Newest first, one line per request: frame, number, verdict, name. */
int SnesRumbleRecent(char *buf, int size);

#ifdef __cplusplus
}
#endif
#endif
