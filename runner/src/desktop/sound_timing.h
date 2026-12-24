#pragma once
/* Sound timing: an on-screen readout of how late an effect is heard
 * (docs/SOUND_TIMING.md). Off by default; costs a test per call while off. */
#include <stdbool.h>
#include <stdint.h>

void SoundTimingSetEnabled(bool on);
bool SoundTimingEnabled(void);
/* Where the sound goes ("Speaker", "Bluetooth"), for the readout. */
void SoundTimingSetOutput(const char *name);

/* A button went down (any thread). */
void SoundTimingPress(void);
/* Simulation thread, after each frame: the effect the game asked its sound
 * driver for in that frame (0 = none), and the S-DSP voices effects play on. */
void SoundTimingFrame(unsigned effect, uint8_t voices);
/* Audio thread, under the APU lock, after a block was rendered: `played` is
 * the native sample the block ends on, `natives` how many it holds. */
void SoundTimingDelivered(uint32_t played, uint32_t natives);

/* Milliseconds from the app handing a block over to it being heard; negative
 * = unknown. Measured on Android (android_audio_probe.c), else unknown. */
double SoundTimingDeviceDelay(void);
void SoundTimingProbe(bool on);
/* "fast", "slow" or "": the kind of path the system granted. */
const char *SoundTimingDevicePath(void);
